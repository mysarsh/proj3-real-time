#include "sim.h"
#include "util.h"
#include "agents.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>


// function to Clean up and free all memory used by families
// This deallocates all the female and baby arrays and their pathfinding data
static void families_free(Simulation *sim) {
    if (!sim || !sim->families) return;  // if nothing to free, exit 
    
    // Loop through each family
    for (int i=0;i<sim->family_count;i++) {
        Family *f = &sim->families[i];
        
        // Free all the female data
        if (f->females) {
            for (int j=0;j<f->female_count;j++) {
                // Each female has a pathfinding buffer, local knowledge, and banana info ,free them all
                free(f->females[j].path);
                f->females[j].path = NULL;
                f->females[j].path_len = 0;
                f->females[j].path_pos = 0;

                free(f->females[j].known);
                f->females[j].known = NULL;
                free(f->females[j].known_bananas);
                f->females[j].known_bananas = NULL;
            }
        }
        
        // Free the female and baby arrays themselves
        free(f->females);
        free(f->babies);
        f->females = NULL;
        f->babies = NULL;
        f->female_count = 0;
        f->baby_count = 0;
    }
    
    // Finally free the families array itself
    free(sim->families);
    sim->families = NULL;
}

// Initialize the simulation - sets up the maze, all families, and prepares threads
bool sim_init(Simulation *sim, const Config *cfg, char *err, int err_cap) {
    if (!sim || !cfg) return false;  // Check that pointers are valid
    
    // Clear everything to a clean state
    memset(sim, 0, sizeof(*sim));
    
    // Copy configuration settings
    sim->cfg = *cfg;

    // entrance is at position (0, 0)
    sim->entrance_x = 0;  
    sim->entrance_y = 0;

    // Set up the mutex lock used to protect shared data from multiple threads
    pthread_mutex_init(&sim->mu, NULL);
    sim->running = true;  // Start with simulation running
    sim->start_ms = now_ms();  // Record start time
    sim->withdrawn_families = 0;  // No families have given up yet
    sim->max_family_basket = 0;
    sim->max_baby_eaten = 0;
    sim->stop_reason[0] = 0;  // Clear stop reason
    
    // Initialize the fight tracking
    sim->active_fight.active = false;
    sim->active_fight.until_ms = 0;
    sim->active_fight.printed = false;
    sim->active_fight.baby_activity_count = 0;

    unsigned int seed = sim->cfg.rng_seed;  // Get seed for random number generator

    // Create and randomize the maze
    if (!maze_init(&sim->maze, sim->cfg.maze_w, sim->cfg.maze_h)) {
        snprintf(err, err_cap, "Failed to allocate maze");
        return false;
    }
    maze_randomize(&sim->maze, sim->cfg.obstacle_density, sim->cfg.banana_density,
                   sim->cfg.max_bananas_per_cell, &seed);

    // calculate distances from each cell to the entrance
    int n = sim->maze.w * sim->maze.h;
    sim->dist_to_entrance = (int*)malloc((size_t)n * sizeof(int));
    if (!sim->dist_to_entrance) {
        snprintf(err, err_cap, "Failed to allocate dist map");
        maze_free(&sim->maze);
        return false;
    }
    maze_flood_fill_dist(&sim->maze, sim->entrance_x, sim->entrance_y, sim->dist_to_entrance);

    // Create all the families
    sim->family_count = sim->cfg.family_count;
    sim->families = (Family*)calloc((size_t)sim->family_count, sizeof(Family));
    if (!sim->families) {
        snprintf(err, err_cap, "Failed to allocate families");
        free(sim->dist_to_entrance);
        maze_free(&sim->maze);
        return false;
    }

    // Initialize each family with its male, female, and babies
    for (int i=0;i<sim->family_count;i++) {
        Family *fam = &sim->families[i];
        fam->id = i;  // Set family ID
        fam->female_count = sim->cfg.females_per_family;
        fam->baby_count = sim->cfg.babies_per_family;
        
        // Allocate arrays for female and babies
        fam->females = (Female*)calloc((size_t)fam->female_count, sizeof(Female));
        fam->babies = (Baby*)calloc((size_t)fam->baby_count, sizeof(Baby));
        if ((!fam->females && fam->female_count>0) || (!fam->babies && fam->baby_count>0)) {
            snprintf(err, err_cap, "Failed to allocate family members");
            families_free(sim);
            free(sim->dist_to_entrance);
            maze_free(&sim->maze);
            return false;
        }

        // Initialize the male of the family
        fam->male.id = i;
        fam->male.energy = sim->cfg.male_energy_max;  // Start with full energy
        fam->male.basket = 0;  // Empty basket at start
        fam->male.fighting = false;
        fam->male.fight_with = -1;
        fam->male.fight_until_ms = 0;
        fam->male.withdrawn = false;  // Male is not withdrawn yet
        fam->male.seed = seed ^ (unsigned int)(i*2654435761u);  // Unique random seed
        fam->male.sim = sim;  // Pointer to simulation

        // Initialize each female in the family
        for (int j=0;j<fam->female_count;j++) {
            Female *fe = &fam->females[j];
            fe->id = j;  // Female's index within family
            fe->family_id = i;  // Which family she belongs to
            fe->x = sim->entrance_x;  // Start at the nest entrance
            fe->y = sim->entrance_y;
            fe->energy = sim->cfg.female_energy_max;  // Full energy at start
            fe->carrying = 0;  // Not carrying anything initially
            fe->total_collected = 0;  // No bananas collected yet
            fe->state = FEMALE_COLLECTING;  // Start by collecting
            fe->active = true;  // Is active
            fe->seed = seed ^ (unsigned int)((i+1)*97531u + (j+1)*4051u);  // Unique random seed

            // Allocate pathfinding buffer
            fe->path = (int*)malloc((size_t)(sim->maze.w * sim->maze.h) * sizeof(int));
            if (!fe->path) {
                snprintf(err, err_cap, "Failed to allocate A* path buffer");
                families_free(sim);
                free(sim->dist_to_entrance);
                sim->dist_to_entrance = NULL;
                maze_free(&sim->maze);
                return false;
            }
            fe->path_len = 0;  // No path yet
            fe->path_pos = 0;  // Not on a path
            // No target yet
            fe->target_x = -1;  
            fe->target_y = -1;

            // Allocate buffers for the female knowledge about the maze
            int cells = sim->maze.w * sim->maze.h;
            fe->known = (unsigned char*)calloc((size_t)cells, 1);  // Track which cells are known/walls
            fe->known_bananas = (int*)malloc((size_t)cells * sizeof(int));  // Track banana counts she's seen
            if (!fe->known || !fe->known_bananas) {
                snprintf(err, err_cap, "Failed to allocate female knowledge buffers");
                families_free(sim);
                free(sim->dist_to_entrance);
                sim->dist_to_entrance = NULL;
                maze_free(&sim->maze);
                return false;
            }
            
            // Initialize knowledge: all cells are unknown initially
            for (int ii=0; ii<cells; ii++) fe->known_bananas[ii] = -1;  // -1 means unknown
            
            // The entrance is known and open from the start
            int eidx = maze_idx(&sim->maze, sim->entrance_x, sim->entrance_y);
            fe->known[eidx] = 1;  // Mark entrance as known open
            fe->known_bananas[eidx] = sim->maze.bananas[eidx];  // Record bananas at entrance
            fe->sim = sim;  // Pointer to simulation
        }

        // Initialize each baby in the family
        for (int b=0;b<fam->baby_count;b++) {
            Baby *ba = &fam->babies[b];
            ba->id = b;  // Baby's index within family
            ba->family_id = i;  // Which family this baby belongs to
            ba->eaten = 0;  // No bananas eaten yet
            ba->active = true;  // Is active
            ba->seed = seed ^ (unsigned int)((i+11)*12347u + (b+7)*9187u);  // Unique random seed
            ba->sim = sim;  // Pointer to simulation
        }
    }

    return true;  // Initialization successful!
}

// Request the simulation to stop with a given reason
// Uses a mutex lock to ensure thread safe access
void sim_request_stop(Simulation *sim, const char *reason) {
    if (!sim) return;  // Safety check
    
    pthread_mutex_lock(&sim->mu);  // Lock so threads can't access while we modify
    if (sim->running) {
        sim->running = false;  // Set running flag to false
        snprintf(sim->stop_reason, sizeof(sim->stop_reason), "%s", reason ? reason : "stopped");
    }
    pthread_mutex_unlock(&sim->mu);  // Release the lock
}

// Check if the simulation should stop based on various conditions
// Checks: time limit, families withdrawing, family basket size, baby food consumption
bool sim_should_stop_locked(Simulation *sim) {
    if (!sim) return true;  // No simulation so Stop.
    if (!sim->running) return true;  // Already marked to stop so Return true.

    // Check if time limit has been reached
    uint64_t elapsed_ms = now_ms() - sim->start_ms;
    if ((int)(elapsed_ms/1000ull) >= sim->cfg.stop_time_seconds) {
        sim->running = false;
        snprintf(sim->stop_reason, sizeof(sim->stop_reason), "Time limit reached (%d s)", sim->cfg.stop_time_seconds);
        return true;
    }

    // Check if enough families have withdrawn
    if (sim->withdrawn_families >= sim->cfg.stop_withdrawn_families) {
        sim->running = false;
        snprintf(sim->stop_reason, sizeof(sim->stop_reason), "Withdrawn families reached (%d)", sim->cfg.stop_withdrawn_families);
        return true;
    }

    // Check if any family has collected enough bananas
    if (sim->max_family_basket >= sim->cfg.stop_family_basket_bananas) {
        sim->running = false;
        snprintf(sim->stop_reason, sizeof(sim->stop_reason), "A family basket reached threshold (%d)", sim->cfg.stop_family_basket_bananas);
        return true;
    }

    // Check if any baby has eaten enough bananas
    if (sim->max_baby_eaten >= sim->cfg.stop_baby_eaten_bananas) {
        sim->running = false;
        snprintf(sim->stop_reason, sizeof(sim->stop_reason), "A baby ate threshold bananas (%d)", sim->cfg.stop_baby_eaten_bananas);
        return true;
    }

    return false;  // No stop condition met, keep running
}

// Start all the threads
// Threads are created in order: males first, then female, then babies
void sim_start(Simulation *sim) {
    if (!sim) return;  // Safety check
    
    // Start all male threads
    for (int i=0;i<sim->family_count;i++) {
        Family *fam = &sim->families[i];
        pthread_create(&fam->male.thread, NULL, male_thread_main, (void*)&fam->male);
    }
    
    // Start all female threads
    for (int i=0;i<sim->family_count;i++) {
        Family *fam = &sim->families[i];
        for (int j=0;j<fam->female_count;j++) {
            pthread_create(&fam->females[j].thread, NULL, female_thread_main, (void*)&fam->females[j]);
        }
    }
    
    // Start all baby threads
    for (int i=0;i<sim->family_count;i++) {
        Family *fam = &sim->families[i];
        for (int b=0;b<fam->baby_count;b++) {
            pthread_create(&fam->babies[b].thread, NULL, baby_thread_main, (void*)&fam->babies[b]);
        }
    }
}

// Wait for all ant threads to finish and clean up all allocated memory
void sim_join_and_destroy(Simulation *sim) {
    if (!sim) return;  // Safety check

    // Request the simulation to stop (if not already stopped)
    sim_request_stop(sim, sim->stop_reason[0] ? sim->stop_reason : "stopping");

    // Wait for all threads to finish their work
    for (int i=0;i<sim->family_count;i++) {
        Family *fam = &sim->families[i];
        
        // Wait for all female threads to finish
        for (int j=0;j<fam->female_count;j++) {
            pthread_join(fam->females[j].thread, NULL);
        }
        
        // Wait for all baby threads to finish
        for (int b=0;b<fam->baby_count;b++) {
            pthread_join(fam->babies[b].thread, NULL);
        }
        
        // Wait for male thread to finish
        pthread_join(fam->male.thread, NULL);
    }

    // Free all memory that was allocated
    families_free(sim);
    free(sim->dist_to_entrance);
    sim->dist_to_entrance = NULL;
    maze_free(&sim->maze);
    
    // Clean up the mutex lock
    pthread_mutex_destroy(&sim->mu);
}

