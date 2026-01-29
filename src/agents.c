#include "agents.h" //include agents api
#include "sim.h" //include sim structs
#include "maze.h" //include maze helpers
#include "util.h" //include utility funcs

#include <stdlib.h> //use malloc/free
#include <stdio.h> //use printf
#include <string.h> //use strcpy

static void shuffle4(int o[4], unsigned int *seed) { //shuffle 4 items
    for (int i=3;i>0;i--) { //fisher-yates loop
        int j = irand_range(seed, 0, i); //pick random index
        int t=o[i]; o[i]=o[j]; o[j]=t; //swap values
    }
}

static int choose_random_step_collecting(Simulation *sim, int x, int y, unsigned int *seed, int *outx, int *outy) { //random valid step
    int o[4] = {0,1,2,3}; //dir order
    shuffle4(o, seed); //randomize dirs
    const int dx[4] = {1,-1,0,0}; //x moves
    const int dy[4] = {0,0,1,-1}; //y moves
    for (int ii=0;ii<4;ii++) { //try 4 dirs
        int k=o[ii]; //take next dir
        int nx=x+dx[k], ny=y+dy[k]; //compute next cell
        if (!maze_in(&sim->maze, nx, ny)) continue; //skip out of bounds
        int ni = maze_idx(&sim->maze, nx, ny); //linear index
        if (sim->maze.wall[ni]) continue; //skip wall
        *outx = nx; *outy = ny; //output move
        return 1; //moved
    }
    *outx = x; *outy = y; //stay put
    return 0; //no move
}

// A* pathfinding helpers (used on EACH FEMALE'S LOCAL KNOWLEDGE, not the true maze). //note local planning
typedef struct { //heap node
    int idx; //cell id
    int f; //priority f
} HeapNode; //end node

static void heap_swap(HeapNode *a, HeapNode *b) { HeapNode t=*a; *a=*b; *b=t; } //swap nodes

static void heap_push(HeapNode *heap, int *sz, HeapNode n) { //push heap
    int i = (*sz)++; //reserve slot
    heap[i] = n; //store node
    while (i > 0) { //bubble up
        int p = (i - 1) / 2; //parent
        if (heap[p].f <= heap[i].f) break; //ok order
        heap_swap(&heap[p], &heap[i]); //swap up
        i = p; //move index
    }
}

static HeapNode heap_pop(HeapNode *heap, int *sz) { //pop min
    HeapNode out = heap[0]; //take root
    heap[0] = heap[--(*sz)]; //move last to root
    int i = 0; //start down-heap
    while (1) { //bubble down
        int l = i*2 + 1, r = i*2 + 2; //children
        int s = i; //smallest
        if (l < *sz && heap[l].f < heap[s].f) s = l; //pick left
        if (r < *sz && heap[r].f < heap[s].f) s = r; //pick right
        if (s == i) break; //done
        heap_swap(&heap[s], &heap[i]); //swap down
        i = s; //continue
    }
    return out; //return min
}

// Pick a banana target and compute an A* path from (sx,sy) to it. //goal + plan
// Stores the full path in me->path (start..goal), and returns the next step. //cache next move
enum { K_UNKNOWN=0, K_OPEN=1, K_WALL=2 }; //knowledge states

static void female_reveal_around_locked(Simulation *sim, Female *me) { //sense around female
    int r = sim->cfg.female_sense_radius; //sense radius
    int w = sim->maze.w, h = sim->maze.h; //maze size
    int cx = me->x, cy = me->y; //current pos
    if (cx < 0 || cy < 0) return; //skip invalid pos
    for (int dy=-r; dy<=r; dy++) { //scan y offset
        for (int dx=-r; dx<=r; dx++) { //scan x offset
            int x = cx + dx; //target x
            int y = cy + dy; //target y
            if (x < 0 || y < 0 || x >= w || y >= h) continue; //skip out
            int idx = y*w + x; //cell index
            if (sim->maze.wall[idx]) { //if real wall
                me->known[idx] = K_WALL; //mark wall
                me->known_bananas[idx] = -1; //no bananas info
            } else { //else open cell
                me->known[idx] = K_OPEN; //mark open
                me->known_bananas[idx] = sim->maze.bananas[idx]; //store bananas count
            }
        }
    }
}

static int astar_next_step_known_locked(Simulation *sim, Female *me, int goal_x, int goal_y, int *outx, int *outy) { //astar next step
    int w = sim->maze.w, h = sim->maze.h; //maze dims
    int n = w*h; //total cells
    int sx = me->x, sy = me->y; //start pos
    if (sx == goal_x && sy == goal_y) { //already at goal
        *outx = sx; *outy = sy; //stay
        return 1; //ok
    }

    // Reuse existing path if it still targets the same goal and next step is not a known wall. //path reuse
    if (me->path_len > 1 && me->path_pos < me->path_len - 1 && //check path valid
        me->target_x == goal_x && me->target_y == goal_y) { //check same goal
        int next_idx = me->path[me->path_pos + 1]; //next cell in path
        if (me->known[next_idx] != K_WALL) { //if not known wall
            *outx = next_idx % w; //decode x
            *outy = next_idx / w; //decode y
            return 1; //use cached step
        }
        // path invalidated by newly learned wall //invalidate reason
        me->path_len = 0; //reset len
        me->path_pos = 0; //reset pos
    }

    me->target_x = goal_x; //save goal x
    me->target_y = goal_y; //save goal y
    me->path_len = 0; //clear path
    me->path_pos = 0; //clear cursor

    int start = sy*w + sx; //start index
    int goal = goal_y*w + goal_x; //goal index

    const int INF = 1<<29; //big number
    int *g = (int*)malloc((size_t)n * sizeof(int)); //g scores
    int *parent = (int*)malloc((size_t)n * sizeof(int)); //parent pointers
    unsigned char *closed = (unsigned char*)calloc((size_t)n, 1); //closed set
    HeapNode *heap = (HeapNode*)malloc((size_t)n * sizeof(HeapNode)); //open heap
    if (!g || !parent || !closed || !heap) { //alloc check
        free(g); free(parent); free(closed); free(heap); //cleanup
        return choose_random_step_collecting(sim, sx, sy, &me->seed, outx, outy); //fallback random
    }
    for (int i=0;i<n;i++) { g[i]=INF; parent[i]=-1; } //init arrays

    int hs = 0; //heap size
    g[start] = 0; //start cost
    int h0 = iabs(sx - goal_x) + iabs(sy - goal_y); //manhattan heuristic
    heap_push(heap, &hs, (HeapNode){ .idx=start, .f=h0 }); //push start

    int found = 0; //found flag
    const int dx[4] = {1,-1,0,0}; //neighbor x
    const int dy[4] = {0,0,1,-1}; //neighbor y

    while (hs > 0) { //search loop
        HeapNode hn = heap_pop(heap, &hs); //get best f
        int cur = hn.idx; //current cell
        if (closed[cur]) continue; //skip duplicates
        closed[cur] = 1; //mark closed
        if (cur == goal) { found = 1; break; } //stop if goal

        int cx = cur % w; //decode x
        int cy = cur / w; //decode y
        for (int k=0;k<4;k++) { //expand 4 neighbors
            int nx = cx + dx[k]; //neighbor x
            int ny = cy + dy[k]; //neighbor y
            if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue; //skip out
            int ni = ny*w + nx; //neighbor idx
            if (me->known[ni] == K_WALL) continue; //skip known wall
            if (closed[ni]) continue; //skip closed

            int step_cost = (me->known[ni] == K_UNKNOWN) ? sim->cfg.astar_unknown_cost : 1; //unknown penalty
            if (step_cost < 1) step_cost = 1; //min cost clamp
            int ng = g[cur] + step_cost; //tentative g
            if (ng < g[ni]) { //better path
                g[ni] = ng; //store g
                parent[ni] = cur; //store parent
                int h = iabs(nx - goal_x) + iabs(ny - goal_y); //heuristic
                int f = ng + h; //f score
                heap_push(heap, &hs, (HeapNode){ .idx=ni, .f=f }); //push candidate
            }
        }
    }

    int ok = 0; //result flag
    if (found) { //if path found
        // Reconstruct into me->path (start..goal) //build path
        int tmp_len = 0; //temp length
        int cur = goal; //start backtracking
        while (cur != -1 && tmp_len < n) { //walk parents
            me->path[tmp_len++] = cur; //store node
            if (cur == start) break; //stop at start
            cur = parent[cur]; //go parent
        }
        if (tmp_len >= 2 && me->path[tmp_len-1] == start) { //ensure valid
            for (int i=0;i<tmp_len/2;i++) { //reverse path
                int t = me->path[i]; //swap temp
                me->path[i] = me->path[tmp_len-1-i]; //swap left
                me->path[tmp_len-1-i] = t; //swap right
            }
            me->path_len = tmp_len; //save len
            me->path_pos = 0; //reset cursor
            int next_idx = me->path[1]; //next step
            *outx = next_idx % w; //decode x
            *outy = next_idx / w; //decode y
            ok = 1; //success
        }
    }
    if (!ok) { //if no path
        ok = choose_random_step_collecting(sim, sx, sy, &me->seed, outx, outy); //random fallback
    }
    free(g); free(parent); free(closed); free(heap); //free memory
    return ok; //return status
}

static int choose_goal_known_banana_locked(Simulation *sim, Female *me, int *gx, int *gy) { //pick nearest known bananas
    int w = sim->maze.w, h = sim->maze.h; //maze size
    int sx = me->x, sy = me->y; //start
    int best_md = 1<<30; //best distance
    int best_x = -1, best_y = -1; //best goal
    for (int y=0;y<h;y++) { //scan all rows
        for (int x=0;x<w;x++) { //scan all cols
            int idx = y*w + x; //cell idx
            if (me->known[idx] != K_OPEN) continue; //need open
            if (me->known_bananas[idx] <= 0) continue; //need bananas
            int md = iabs(x - sx) + iabs(y - sy); //manhattan dist
            if (md < best_md) { //better
                best_md = md; best_x = x; best_y = y; //save best
            } else if (md == best_md && frand01(&me->seed) < 0.25f) { //tie random
                best_x = x; best_y = y; //break ties
            }
        }
    }
    if (best_x < 0) return 0; //no target
    *gx = best_x; *gy = best_y; //output goal
    return 1; //found goal
}

// Frontier = unknown cell adjacent to known open. //exploration target
static int choose_goal_frontier_locked(Simulation *sim, Female *me, int *gx, int *gy) { //pick nearest frontier
    int w = sim->maze.w, h = sim->maze.h; //maze size
    int sx = me->x, sy = me->y; //start
    int best_md = 1<<30; //best dist
    int best_x = -1, best_y = -1; //best cell
    const int dx[4] = {1,-1,0,0}; //adj x
    const int dy[4] = {0,0,1,-1}; //adj y
    for (int y=0;y<h;y++) { //scan y
        for (int x=0;x<w;x++) { //scan x
            int idx = y*w + x; //cell index
            if (me->known[idx] != K_UNKNOWN) continue; //need unknown
            // check adjacency //frontier check
            int adj_open = 0; //flag open neighbor
            for (int k=0;k<4;k++) { //check 4 neighbors
                int ax = x + dx[k], ay = y + dy[k]; //adj coords
                if (ax < 0 || ay < 0 || ax >= w || ay >= h) continue; //skip out
                int ai = ay*w + ax; //adj index
                if (me->known[ai] == K_OPEN) { adj_open = 1; break; } //frontier found
            }
            if (!adj_open) continue; //must touch open
            int md = iabs(x - sx) + iabs(y - sy); //distance
            if (md < best_md) { //better
                best_md = md; best_x = x; best_y = y; //save
            } else if (md == best_md && frand01(&me->seed) < 0.2f) { //tie random
                best_x = x; best_y = y; //pick sometimes
            }
        }
    }
    if (best_x < 0) return 0; //none
    *gx = best_x; *gy = best_y; //output
    return 1; //ok
}

static void update_global_max_locked(Simulation *sim) { //update leaderboard values
    int max_basket = 0; //max male basket
    int max_eaten = 0; //max baby eaten
    for (int i=0;i<sim->family_count;i++) { //loop families
        Family *fam = &sim->families[i]; //get family
        if (fam->male.basket > max_basket) max_basket = fam->male.basket; //track basket max
        for (int b=0;b<fam->baby_count;b++) { //loop babies
            if (fam->babies[b].eaten > max_eaten) max_eaten = fam->babies[b].eaten; //track eaten max
        }
    }
    sim->max_family_basket = max_basket; //store max basket
    sim->max_baby_eaten = max_eaten; //store max eaten
}

static void withdraw_family_locked(Simulation *sim, int family_id) { //withdraw a whole family
    if (family_id < 0 || family_id >= sim->family_count) return; //validate id
    Family *fam = &sim->families[family_id]; //get family
    if (fam->male.withdrawn) return; //skip if already withdrawn

    fam->male.withdrawn = true; //mark withdrawn
    fam->male.fighting = false; //stop fighting
    fam->male.fight_with = -1; //clear opponent

    for (int j=0;j<fam->female_count;j++) { //disable females
        fam->females[j].active = false; //stop thread work
        fam->females[j].state = FEMALE_WITHDRAWN; //set state
        fam->females[j].x = -1; //remove from maze
        fam->females[j].y = -1; //remove from maze
    }
    for (int b=0;b<fam->baby_count;b++) { //disable babies
        fam->babies[b].active = false; //stop baby
    }
    sim->withdrawn_families += 1; //count withdrawn
}

static void maybe_female_fight_locked(Simulation *sim, Female *me) { //female fight logic
    if (!me || me->state != FEMALE_RETURNING) return; //only returning
    if (me->carrying <= 0) return; //must carry bananas

    // Clear fighting state if expired //timeout handling
    uint64_t t = now_ms(); //current time
    if (me->fighting && t > me->fight_until_ms) { //if expired
        me->fighting = false; //stop fight
        me->fight_with = -1; //clear target
    }

    // Find any other returning female on same cell //collision scan
    for (int i=0;i<sim->family_count;i++) { //scan families
        Family *fam = &sim->families[i]; //family ptr
        for (int j=0;j<fam->female_count;j++) { //scan females
            Female *other = &fam->females[j]; //other female
            if (other == me) continue; //skip self
            if (!other->active) continue; //skip inactive
            if (other->state != FEMALE_RETURNING) continue; //only returning
            if (other->x != me->x || other->y != me->y) continue; //need same cell
            if (other->carrying <= 0) continue; //must carry
            if (me->fighting || other->fighting) continue;  // Skip if already in a fight //avoid double fight

            float p = sim->cfg.female_fight_prob_base + sim->cfg.female_fight_prob_per_banana * (float)(me->carrying + other->carrying); //fight prob
            if (p > 0.85f) p = 0.85f; //cap prob
            if (frand01(&me->seed) > p) return; //no fight

            // Start fight and resolve //begin fight
            uint64_t until = now_ms() + 4000ull;  // 4000ms (4s) fight duration for female fights //duration
            me->fighting = true; me->fight_with = other->id; me->fight_until_ms = until; //set me fight
            other->fighting = true; other->fight_with = me->id; other->fight_until_ms = until; //set other fight

            // Determine winner: energy + random //scoring
            int score_me = me->energy + irand_range(&me->seed, 0, 30); //me score
            int score_ot = other->energy + irand_range(&me->seed, 0, 30); //other score
            Female *win = (score_me >= score_ot) ? me : other; //pick winner
            Female *lose = (win == me) ? other : me; //pick loser

            // Store energy and bananas before changes //for logs
            int win_energy_before = win->energy; //winner energy before
            int lose_energy_before = lose->energy; //loser energy before
            int bananas_transferred = lose->carrying; //amount stolen

            win->carrying += lose->carrying; //transfer bananas
            lose->carrying = 0; //loser loses all

            int win_energy_loss = irand_range(&me->seed, 2, 8); //winner energy loss
            int lose_energy_loss = irand_range(&me->seed, 6, 16); //loser energy loss
            win->energy -= win_energy_loss; //apply winner loss
            lose->energy -= lose_energy_loss; //apply loser loss
            if (lose->energy < 0) lose->energy = 0; //clamp loser
            if (win->energy < 0) win->energy = 0; //clamp winner

            printf("⚔ FEMALE FIGHT: Family %d female WINS vs Family %d female\n", win->family_id, lose->family_id); //print result
            printf("  Bananas stolen: %d\n", bananas_transferred); //print stolen
            printf("  Family %d: Energy %d -> %d (-%d)\n", win->family_id, win_energy_before, win->energy, win_energy_loss); //print winner energy
            printf("  Family %d: Energy %d -> %d (-%d)\n", lose->family_id, lose_energy_before, lose->energy, lose_energy_loss); //print loser energy

            // Store in display structure //ui struct fill
            sim->active_fight.active = true; //mark active
            sim->active_fight.until_ms = now_ms() + 4000ull; //set until
            sim->active_fight.winner_id = win->family_id; //winner family id
            sim->active_fight.loser_id = lose->family_id; //loser family id
            sim->active_fight.bananas_stolen = bananas_transferred; //store stolen
            sim->active_fight.eaten_during_fight = 0;  // Females don't have baby stealing //no eaten tracking
            sim->active_fight.winner_energy_before = win_energy_before; //store winner before
            sim->active_fight.loser_energy_before = lose_energy_before; //store loser before
            sim->active_fight.winner_energy_after = win->energy; //store winner after
            sim->active_fight.loser_energy_after = lose->energy; //store loser after
            sim->active_fight.is_male_fight = false; //mark female fight
            sim->active_fight.printed = false; //allow print later
            strcpy(sim->active_fight.type, "FEMALE"); //set type
            return; //done
        }
    }
}

void* female_thread_main(void *arg) { //female worker thread
    Female *me = (Female*)arg; //cast arg
    if (!me || !me->sim) return NULL; //validate pointers
    Simulation *sim = (Simulation*)me->sim; //get sim ptr

    while (1) { //main loop
        sleep_ms(sim->cfg.female_step_ms); //tick sleep

        pthread_mutex_lock(&sim->mu); //lock sim
        if (sim_should_stop_locked(sim) || !me->active) { //stop conditions
            pthread_mutex_unlock(&sim->mu); //unlock
            break; //exit loop
        }

        // If family withdrawn, stop. //family stop rule
        if (sim->families[me->family_id].male.withdrawn) { //check dad withdrawn
            me->active = false; //disable female
            me->state = FEMALE_WITHDRAWN; //set state
            me->x = -1; me->y = -1; //remove from map
            pthread_mutex_unlock(&sim->mu); //unlock
            break; //exit
        }

        // Clear fighting state if expired //timeout
        uint64_t t = now_ms(); //now
        if (me->fighting && t > me->fight_until_ms) { //if expired
            me->fighting = false; //stop fight
            me->fight_with = -1; //clear id
        }

        // Rest if low energy //energy management
        if (me->energy <= sim->cfg.female_energy_low && me->state != FEMALE_WITHDRAWN) { //check low
            me->state = FEMALE_RESTING; //set resting
            pthread_mutex_unlock(&sim->mu); //unlock while sleeping
            sleep_ms(sim->cfg.female_rest_ms); //rest delay
            pthread_mutex_lock(&sim->mu); //relock
            if (!me->active || sim_should_stop_locked(sim)) { pthread_mutex_unlock(&sim->mu); break; } //recheck stop
            me->energy = sim->cfg.female_energy_max; //refill energy
            me->state = (me->carrying >= sim->cfg.female_quota) ? FEMALE_RETURNING : FEMALE_COLLECTING; //resume state
        }

        // Always update local knowledge around current position. //sense now
        female_reveal_around_locked(sim, me); //update known map

        if (me->state == FEMALE_COLLECTING) { //collecting mode
            // Don't move or use energy while fighting //freeze in fight
            if (!me->fighting) { //only move if not fighting
                int gx=-1, gy=-1; //goal coords
                if (!choose_goal_known_banana_locked(sim, me, &gx, &gy)) { //try known banana goal
                    // No bananas sensed yet -> explore toward nearest frontier. //explore
                    (void)choose_goal_frontier_locked(sim, me, &gx, &gy); //pick frontier
                }

                int nx=me->x, ny=me->y; //next coords init
                if (gx >= 0) { //if have goal
                    astar_next_step_known_locked(sim, me, gx, gy, &nx, &ny); //plan next step
                } else { //no goal
                    choose_random_step_collecting(sim, me->x, me->y, &me->seed, &nx, &ny); //random move
                }

                // Attempt move (unknown may be a wall in the real maze). //execute move
                if (nx != me->x || ny != me->y) { //if moving
                    int ni = maze_idx(&sim->maze, nx, ny); //target index
                    if (sim->maze.wall[ni]) { //hit real wall
                        // Bump: discover wall. //learn wall
                        me->known[ni] = K_WALL; //mark known wall
                        me->known_bananas[ni] = -1; //clear bananas
                        me->energy -= sim->cfg.female_bump_penalty; //penalize energy
                        if (me->energy < 0) me->energy = 0; //clamp
                        me->path_len = 0; me->path_pos = 0; //reset path
                        me->target_x = -1; me->target_y = -1; //reset target
                    } else { //open cell
                        me->x = nx; me->y = ny; //apply move
                        me->known[ni] = K_OPEN; //mark open
                        me->known_bananas[ni] = sim->maze.bananas[ni]; //snapshot bananas
                        if (me->path_len > 1 && me->path_pos < me->path_len - 1) { //if using path
                            int expected = me->path[me->path_pos + 1]; //expected next
                            if (expected == ni) me->path_pos++; else { me->path_len=0; me->path_pos=0; } //advance or reset
                        }
                    }
                }

                me->energy -= irand_range(&me->seed, 1, 3); //move cost
                if (me->energy < 0) me->energy = 0; //clamp
            }

            // Reveal after movement too. //sense after move
            female_reveal_around_locked(sim, me); //update again

            // Collect bananas (only possible when standing on the cell). //pickup logic
            int idx = maze_idx(&sim->maze, me->x, me->y); //current idx
            if (sim->maze.bananas[idx] > 0 && me->carrying < sim->cfg.female_quota) { //if bananas and capacity
                int need = sim->cfg.female_quota - me->carrying; //needed to quota
                int take = sim->maze.bananas[idx] < need ? sim->maze.bananas[idx] : need; //take min
                sim->maze.bananas[idx] -= take; //remove from cell
                me->carrying += take; //add to carrying
                me->total_collected += take; //stats
                me->energy -= take; //eating/effort cost
                if (me->energy < 0) me->energy = 0; //clamp
                // Update local snapshot //sync memory
                me->known[idx] = K_OPEN; //cell open
                me->known_bananas[idx] = sim->maze.bananas[idx]; //update remaining
                // Force replan (target pile changed) //replan
                me->path_len = 0; me->path_pos = 0; //reset path
                me->target_x = -1; me->target_y = -1; //reset target
            }

            if (me->carrying >= sim->cfg.female_quota) me->state = FEMALE_RETURNING; //switch state

        } else if (me->state == FEMALE_RETURNING) { //returning mode
            // Don't move or use energy while fighting //freeze in fight
            if (!me->fighting) { //only move if not fighting
                int nx=me->x, ny=me->y; //next coords
                astar_next_step_known_locked(sim, me, sim->entrance_x, sim->entrance_y, &nx, &ny); //plan to entrance

                if (nx != me->x || ny != me->y) { //if moving
                    int ni = maze_idx(&sim->maze, nx, ny); //target idx
                    if (sim->maze.wall[ni]) { //hit wall
                        me->known[ni] = K_WALL; //learn wall
                        me->known_bananas[ni] = -1; //clear bananas
                        me->energy -= sim->cfg.female_bump_penalty; //penalty
                        if (me->energy < 0) me->energy = 0; //clamp
                        me->path_len = 0; me->path_pos = 0; //reset path
                        me->target_x = -1; me->target_y = -1; //reset target
                    } else { //open
                        me->x = nx; me->y = ny; //move
                        me->known[ni] = K_OPEN; //mark open
                        me->known_bananas[ni] = sim->maze.bananas[ni]; //snapshot
                        if (me->path_len > 1 && me->path_pos < me->path_len - 1) { //if on path
                            int expected = me->path[me->path_pos + 1]; //expected
                            if (expected == ni) me->path_pos++; else { me->path_len=0; me->path_pos=0; } //advance/reset
                        }
                    }
                }

                me->energy -= irand_range(&me->seed, 1, 3); //move cost
                if (me->energy < 0) me->energy = 0; //clamp
            }
            female_reveal_around_locked(sim, me); //sense while returning

            maybe_female_fight_locked(sim, me); //try female fight

            if (me->x == sim->entrance_x && me->y == sim->entrance_y) { //if at entrance
                Male *dad = &sim->families[me->family_id].male; //get dad
                dad->basket += me->carrying; //deposit bananas
                me->carrying = 0; //clear load
                me->state = FEMALE_COLLECTING; //go collect again
                me->path_len = 0; me->path_pos = 0; //reset path
                me->target_x = -1; me->target_y = -1; //reset target
                update_global_max_locked(sim); //refresh maxes
            }
        }

        update_global_max_locked(sim); //keep max updated
        sim_should_stop_locked(sim); //recheck stop by rules
        pthread_mutex_unlock(&sim->mu); //unlock
    }

    return NULL; //thread exit
}

void* male_thread_main(void *arg) { //male worker thread
    Male *me = (Male*)arg; //cast arg
    if (!me || !me->sim) return NULL; //validate
    Simulation *sim = (Simulation*)me->sim; //get sim

    while (1) { //main loop
        sleep_ms(sim->cfg.male_tick_ms); //tick sleep

        pthread_mutex_lock(&sim->mu); //lock
        if (sim_should_stop_locked(sim)) { pthread_mutex_unlock(&sim->mu); break; } //stop check

        int my_id = me->id; //cache id
        if (me->withdrawn) { //if withdrawn
            pthread_mutex_unlock(&sim->mu); //unlock
            continue; //skip tick
        }

        // Recover a little when not fighting //regen energy
        if (!me->fighting) { //if not fighting
            me->energy += 1; //add energy
            if (me->energy > sim->cfg.male_energy_max) me->energy = sim->cfg.male_energy_max; //cap energy
        }

        // If energy too low, withdraw family //withdraw rule
        if (me->energy <= sim->cfg.male_energy_low_withdraw) { //check low
            withdraw_family_locked(sim, my_id); //withdraw family
            update_global_max_locked(sim); //update max
            sim_should_stop_locked(sim); //recheck stop
            pthread_mutex_unlock(&sim->mu); //unlock
            continue; //next loop
        }

        // Clear fighting state if expired //timeout
        uint64_t t = now_ms(); //now
        if (me->fighting && t > me->fight_until_ms) { //if expired
            me->fighting = false; //stop fight
            me->fight_with = -1; //clear opponent
        }

        // Try to start a fight with neighbor //fight attempt
        int n = sim->family_count; //num families
        int dir = (irand_range(&me->seed, 0, 1) == 0) ? -1 : 1; //pick left/right
        int opp_id = (my_id + dir + n) % n; //wrap neighbor id
        Male *opp = &sim->families[opp_id].male; //opponent male

        if (!me->fighting && !opp->withdrawn && !opp->fighting) { //only if both free
            float p = sim->cfg.male_fight_prob_base + sim->cfg.male_fight_prob_per_banana * (float)me->basket; //prob by basket
            if (p > 0.7f) p = 0.7f; //cap prob
            if (frand01(&me->seed) < p) { //fight triggers
                // Start fight and resolve //begin fight
                uint64_t until = now_ms() + 4500ull;  // 4500ms (4.5s) fight duration for male fights //duration
                me->fighting = true; me->fight_with = opp_id; me->fight_until_ms = until; //set me fight
                opp->fighting = true; opp->fight_with = my_id; opp->fight_until_ms = until; //set opp fight

                int score_me = me->energy + irand_range(&me->seed, 0, 40) + me->basket/5; //me score
                int score_opp = opp->energy + irand_range(&me->seed, 0, 40) + opp->basket/5; //opp score

                Male *winner = (score_me >= score_opp) ? me : opp; //pick winner
                Male *loser  = (winner == me) ? opp : me; //pick loser

                // Store energy before changes //for ui/log
                int winner_energy_before = winner->energy; //winner before
                int loser_energy_before = loser->energy; //loser before
                int bananas_transferred = loser->basket; //bananas stolen

                winner->basket += loser->basket; //transfer basket
                loser->basket = 0; //clear loser basket

                int winner_energy_loss = irand_range(&me->seed, 6, 14); //winner loss
                int loser_energy_loss = irand_range(&me->seed, 10, 22); //loser loss
                winner->energy -= winner_energy_loss; //apply
                loser->energy -= loser_energy_loss; //apply
                if (winner->energy < 0) winner->energy = 0; //clamp
                if (loser->energy < 0) loser->energy = 0; //clamp

                int winner_id = winner->id; //cache winner id
                int loser_id = loser->id; //cache loser id
                // Store in display structure //fill ui struct
                sim->active_fight.active = true; //mark active
                sim->active_fight.until_ms = now_ms() + 4500ull; //set until
                sim->active_fight.winner_id = winner_id; //store winner
                sim->active_fight.loser_id = loser_id; //store loser
                sim->active_fight.bananas_stolen = bananas_transferred; //store stolen
                sim->active_fight.eaten_during_fight = 0;  // Will be updated as babies eat during fight //init eaten
                sim->active_fight.baby_activity_count = 0;  // Reset baby activity tracking //reset tracking
                sim->active_fight.winner_energy_before = winner_energy_before; //before winner
                sim->active_fight.loser_energy_before = loser_energy_before; //before loser
                sim->active_fight.winner_energy_after = winner->energy; //after winner
                sim->active_fight.loser_energy_after = loser->energy; //after loser
                sim->active_fight.is_male_fight = true; //male fight flag
                sim->active_fight.printed = false; //allow printing
                strcpy(sim->active_fight.type, "MALE");            } //set type then close
        }

        update_global_max_locked(sim); //update maxes
        sim_should_stop_locked(sim); //check stop
        pthread_mutex_unlock(&sim->mu); //unlock
    }

    return NULL; //thread exit
}

void* baby_thread_main(void *arg) { //baby worker thread
    Baby *me = (Baby*)arg; //cast arg
    if (!me || !me->sim) return NULL; //validate
    Simulation *sim = (Simulation*)me->sim; //get sim

    while (1) { //main loop
        sleep_ms(sim->cfg.baby_step_ms); //tick sleep

        pthread_mutex_lock(&sim->mu); //lock
        if (sim_should_stop_locked(sim) || !me->active) { pthread_mutex_unlock(&sim->mu); break; } //stop/inactive

        // If family withdrawn, baby stops. //withdraw rule
        if (sim->families[me->family_id].male.withdrawn) { //check dad withdrawn
            me->active = false; //disable baby
            pthread_mutex_unlock(&sim->mu); //unlock
            break; //exit
        }

        // Find a current fight not involving our own dad, if possible //pick victim fight
        uint64_t t = now_ms(); //now
        int fight_ids[64]; //candidate fights
        int fcnt = 0; //count fights
        for (int i=0;i<sim->family_count && fcnt<64;i++) { //scan families
            Male *m = &sim->families[i].male; //male ptr
            if (m->withdrawn) continue; //skip withdrawn
            if (m->fighting && t <= m->fight_until_ms) { //if active fight
                fight_ids[fcnt++] = i; //store id
            }
        }

        if (fcnt > 0) { //if any fights
            int pick = fight_ids[irand_range(&me->seed, 0, fcnt-1)]; //random fight
            int target = pick; //target family id
            if (target == me->family_id) { //if picked own family
                // try opponent //redirect
                int opp = sim->families[target].male.fight_with; //get opponent id
                if (opp >= 0) target = opp; //switch target
            }
            // Prefer stealing from someone else //avoid self
            if (target == me->family_id && fcnt > 1) { //if still self and others exist
                for (int tries=0; tries<5; tries++) { //few retries
                    int t2 = fight_ids[irand_range(&me->seed, 0, fcnt-1)]; //new pick
                    if (t2 != me->family_id) { target = t2; break; } //accept other
                }
            }

            Male *victim = &sim->families[target].male; //victim dad
            int available = victim->basket; //available bananas
            if (available > 0) { //if can steal
                int steal = irand_range(&me->seed, 1, sim->cfg.baby_steal_max); //steal amount
                if (steal > available) steal = available; //cap by available
                victim->basket -= steal; //remove from victim

                int eaten_amount = 0; //track eaten
                int basket_amount = 0; //track to basket

                if (frand01(&me->seed) < sim->cfg.baby_eat_prob) { //decide eat vs bring
                    me->eaten += steal; //increase eaten total
                    eaten_amount = steal; //record eaten
                    // Track eaten during active fight if this steal happened during a male fight //fight stats
                    if (sim->active_fight.active && sim->active_fight.is_male_fight) { //only male fight
                        uint64_t t = now_ms(); //now
                        if (t <= sim->active_fight.until_ms) { //still in fight window
                            sim->active_fight.eaten_during_fight += steal; //add eaten during fight
                            
                            // Find or create entry for this baby //per-baby stats
                            int found = -1; //index not found
                            for (int i = 0; i < sim->active_fight.baby_activity_count; i++) { //scan entries
                                if (sim->active_fight.baby_activity[i].baby_id == me->id && //match baby id
                                    sim->active_fight.baby_activity[i].family_id == me->family_id) { //match family id
                                    found = i; //store found index
                                    break; //stop scan
                                }
                            }
                            if (found >= 0) { //if exists
                                sim->active_fight.baby_activity[found].eaten += eaten_amount; //add eaten
                            } else if (sim->active_fight.baby_activity_count < 64) { //if space
                                BabyActivityDuringFight *activity = &sim->active_fight.baby_activity[sim->active_fight.baby_activity_count]; //new entry
                                activity->baby_id = me->id; //set baby id
                                activity->family_id = me->family_id; //set family id
                                activity->eaten = eaten_amount; //set eaten
                                activity->to_basket = 0; //set basket 0
                                sim->active_fight.baby_activity_count++; //inc count
                            }
                        }
                    }
                } else { //else bring to basket
                    sim->families[me->family_id].male.basket += steal; //add to own dad basket
                    basket_amount = steal; //record basket
                    
                    // Track to_basket during active fight if this steal happened during a male fight //fight stats
                    if (sim->active_fight.active && sim->active_fight.is_male_fight) { //only male fight
                        uint64_t t = now_ms(); //now
                        if (t <= sim->active_fight.until_ms) { //still active
                            // Find or create entry for this baby //per-baby stats
                            int found = -1; //not found
                            for (int i = 0; i < sim->active_fight.baby_activity_count; i++) { //scan entries
                                if (sim->active_fight.baby_activity[i].baby_id == me->id && //match baby id
                                    sim->active_fight.baby_activity[i].family_id == me->family_id) { //match family
                                    found = i; //store index
                                    break; //stop
                                }
                            }
                            if (found >= 0) { //if exists
                                sim->active_fight.baby_activity[found].to_basket += basket_amount; //add basket
                            } else if (sim->active_fight.baby_activity_count < 64) { //if space
                                BabyActivityDuringFight *activity = &sim->active_fight.baby_activity[sim->active_fight.baby_activity_count]; //new entry
                                activity->baby_id = me->id; //set baby id
                                activity->family_id = me->family_id; //set family id
                                activity->eaten = 0; //set eaten 0
                                activity->to_basket = basket_amount; //set basket
                                sim->active_fight.baby_activity_count++; //inc count
                            }
                        }
                    }
                }

                update_global_max_locked(sim); //update max after steal
            }
        }

        sim_should_stop_locked(sim); //stop check
        pthread_mutex_unlock(&sim->mu); //unlock
    }

    return NULL; //thread exit
}
