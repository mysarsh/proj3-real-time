#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>

typedef struct {
    int maze_w;
    int maze_h;
    float obstacle_density;  // 0..1
    float banana_density;    // 0..1
    int max_bananas_per_cell;

    int family_count;
    int females_per_family;
    int babies_per_family;

    int female_quota;        // bananas collected before returning
    int female_energy_max;
    int female_energy_low;   // rest threshold
    int female_rest_ms;
    int female_step_ms;

    // Realistic exploration: females start with no knowledge of walls/bananas.
    // They learn via sensing and by bumping into previously unknown walls.
    int female_sense_radius;  // reveal radius around each female per step
    int astar_unknown_cost;   // A* move cost for UNKNOWN cells (>=1)
    int female_bump_penalty;  // energy penalty when bumping into a wall

    int male_energy_max;
    int male_energy_low_withdraw;
    int male_tick_ms;

    float female_fight_prob_base;
    float female_fight_prob_per_banana;

    float male_fight_prob_base;
    float male_fight_prob_per_banana;

    int baby_step_ms;
    int baby_steal_max;
    float baby_eat_prob;

    int stop_withdrawn_families;
    int stop_family_basket_bananas;
    int stop_baby_eaten_bananas;
    int stop_time_seconds;

    unsigned int rng_seed;
    float hud_width;
    float male_fight_viz_size;    // visual size multiplier for male fight icons
    float male_fight_viz_sep;     // separation multiplier between fighters

    bool show_debug;
} Config; 

Config config_defaults(void);
bool config_load(const char *path, Config *out, char *err, int err_cap);

#endif
