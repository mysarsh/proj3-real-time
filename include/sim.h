#ifndef SIM_H
#define SIM_H

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "maze.h"

typedef struct Simulation Simulation;

// different states that a female can be in while doing her job
typedef enum {
    FEMALE_COLLECTING = 0,  // looking for and collecting bananas
    FEMALE_RETURNING = 1,   // carrying bananas back home
    FEMALE_RESTING = 2,     // resting to recover energy
    FEMALE_WITHDRAWN = 3    // given up and staying home
} FemaleState;

// represents a female in the simulation
typedef struct {
    int id;                   // unique ID for this female
    int family_id;            // which family this female belongs to
    int x, y;                 // current position in maze (-1 if not in maze)
    int energy;               // how much energy this female has left
    int carrying;             // how many bananas is this female carrying right now
    int total_collected;      // total bananas this female has ever collected
    FemaleState state;        // what is this female currently doing
    bool active;              // is she still active in the simulation
    bool fighting;            // is she currently in a fight
    int fight_with;           // ID of the opponent if fighting
    uint64_t fight_until_ms;  // when will the current fight end

    pthread_t thread;         // the thread that controls this female
    unsigned int seed;        // random number seed for this female

     // A* pathfinding data
    // helps the female find a path to bananas
    int *path;                // Array that stores the path
    int path_len;             // Total length of the path
    int path_pos;             // Current position along the path
    int target_x;             // X coordinate of where we are trying to go
    int target_y;             // Y coordinate of where we are trying to go


    // what this female learned about the maze 
    // 0 = unknown cell, 1 = known to be open, 2 = known to be a wall
    unsigned char *known;
    // How many bananas does this female think are in each cell (-1 means unknown)
    int *known_bananas;

    Simulation *sim;          // pointer back to the main simulation
} Female;

// Represents a male in the simulation
typedef struct {
    int id;                   // unique ID for this male
    int energy;               // his energy level
    int basket;               // how many bananas are in his basket (family food storage)
    bool fighting;            // is he currently fighting
    int fight_with;           // ID of opponent male if fighting
    uint64_t fight_until_ms;  // when will the fight end
    bool withdrawn;           // has this male given up

    pthread_t thread;         // the thread that controls this male
    unsigned int seed;        // random number seed for this male

    Simulation *sim;          // pointer back to the main simulation
} Male;

// Represents a baby in the simulation
typedef struct {
    int id;                   // unique ID for this baby
    int family_id;            // which family this baby belongs to
    int eaten;                // how many bananas has this baby eaten so far
    bool active;              // is this baby still alive and active

    pthread_t thread;         // the thread that controls this baby
    unsigned int seed;        // random number seed for this ant

    Simulation *sim;          // pointer back to the main simulation
} Baby;

// represents a whole family ( male, female, and babies)
typedef struct {
    int id;                   // family ID
    Male male;                // the male in this family
    Female *females;          // array of female in this family
    int female_count;         // how many female in this family
    Baby *babies;             // array of baby in this family
    int baby_count;           // how many baby in this family
} Family;

// tracks what a baby did during a fight
typedef struct {
    int baby_id;              // which baby are we tracking
    int family_id;            // which family the baby belongs to
    int eaten;                // how many bananas it ate during the fight
    int to_basket;            // how many it put into the family basket
} BabyActivityDuringFight;

// tracks details about fight
typedef struct {
    bool active;                                  // is there a fight happening right now
    uint64_t until_ms;                            // when will this fight end
    int winner_id;                                // ID of whoever is winning
    int loser_id;                                 // ID of whoever is losing
    int bananas_stolen;                           // how many bananas got stolen during the fight
    int eaten_during_fight;                       // how many bananas the babies ate during this fight
    int winner_energy_before;                     // winner's energy at start of fight
    int loser_energy_before;                      // loser's energy at start of fight
    int winner_energy_after;                      // winner's energy at end of fight
    int loser_energy_after;                       // loser's energy at end of fight
    bool is_male_fight;                           // was this a male fight or female fight
    bool printed;                                 // have we already printed the final stats for this fight
    char type[32];                                // "MALE" or "FEMALE" (the type of fight)
    
    // Keep track of what each baby did during this fight
    BabyActivityDuringFight baby_activity[64];
    int baby_activity_count;                      // how many babies took part
} ActiveFightDisplay;

// The main simulation
struct Simulation {
    Config cfg;                           // the configuration settings for this simulation
    Maze maze;                            // the maze

    int entrance_x;                       // X coordinate of the entrance
    int entrance_y;                       // Y coordinate of the entrance

    // distances from every cell to the entrance (helps pathfinding)
    int *dist_to_entrance;                

    Family *families;                     // Array of all families in the simulation
    int family_count;                     // How many families we have

    // Thread synchronization and global simulation state
    pthread_mutex_t mu;                   // Lock to protect shared data when multiple threads access it
    bool running;                         // Is the simulation still running
    uint64_t start_ms;                    // When did the simulation start (in milliseconds)

    int withdrawn_families;               // How many families have given up
    int max_family_basket;                // Highest number of bananas in any family's basket
    int max_baby_eaten;                   // Most bananas eaten by any single baby

    char stop_reason[256];                // Why did the simulation stop

    // Keep track of the current fight happening
    ActiveFightDisplay active_fight;
};

// Initialize the simulation with all the families, maze, and threads
bool sim_init(Simulation *sim, const Config *cfg, char *err, int err_cap);

// Create all the threads and let them start working
void sim_start(Simulation *sim);

// Ask the simulation to stop running
void sim_request_stop(Simulation *sim, const char *reason);

// Check if the simulation should stop (checks all stop conditions)
bool sim_should_stop_locked(Simulation *sim);

// Wait for all threads to finish and clean up all memory
void sim_join_and_destroy(Simulation *sim);

#endif
