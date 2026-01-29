#include "config.h"
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <ctype.h>

// Removes leading and trailing whitespace from a string
static void trim(char *s) {
    // Trim leading whitespace by moving non-space characters to start
    char *p = s;
    while (*p && isspace((unsigned char)*p)) p++;
    if (p != s) memmove(s, p, strlen(p) + 1);
    // Trim trailing whitespace by null-terminating at last non-space
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n-1])) s[--n] = 0;
}

// Returns a Config struct populated with default simulation parameters
// Returns a Config struct populated with default simulation parameters
Config config_defaults(void) {
    Config c;
    // Maze dimensions
    c.maze_w = 40;
    c.maze_h = 30;
    // Maze generation parameters
    c.obstacle_density = 0.18f;
    c.banana_density = 0.12f;
    c.max_bananas_per_cell = 6;

    // Family structure configuration
    c.family_count = 4;
    c.females_per_family = 2;
    c.babies_per_family = 2;

    // Female agent parameters
    c.female_quota = 8;
    c.female_energy_max = 100;
    c.female_energy_low = 25;
    c.female_rest_ms = 900;
    c.female_step_ms = 80;

    // Female exploration and pathfinding parameters
    c.female_sense_radius = 4;
    c.astar_unknown_cost = 3;  // Cost for unknown cells in pathfinding
    c.female_bump_penalty = 8;  // Penalty when bumping into obstacles

    // Male agent parameters
    c.male_energy_max = 140;
    c.male_energy_low_withdraw = 25;
    c.male_tick_ms = 350;  // Time between male agent actions

    // Combat probability parameters for females
    c.female_fight_prob_base = 0.05f;
    c.female_fight_prob_per_banana = 0.012f;  // Increases with banana count

    // Combat probability parameters for males
    c.male_fight_prob_base = 0.02f;
    c.male_fight_prob_per_banana = 0.0022f;  // Increases with banana count

    // Baby agent parameters
    c.baby_step_ms = 200;
    c.baby_steal_max = 3;      // Max bananas baby can steal at once
    c.baby_eat_prob = 0.55f;   // Probability baby eats stolen banana

    // Simulation stopping conditions
    c.stop_withdrawn_families = 3;
    c.stop_family_basket_bananas = 120;  // Stop if family collects this many
    c.stop_baby_eaten_bananas = 40;     // Stop if babies eat this many
    c.stop_time_seconds = 120;          // Stop after this duration

    // Rendering and random number generation parameters
    c.rng_seed = 123456789u;
    c.hud_width = 14.0f;
    c.male_fight_viz_size = 1.0f;  // Size of male combat visualization
    c.male_fight_viz_sep = 1.0f;   // Separation between male fight displays
    c.show_debug = false;          // Debug display flag
    return c; 
}

// Parses a string as a signed integer, returns 1 if successful, 0 otherwise
static int parse_int(const char *v, int *out) {
    char *end=NULL;
    long x = strtol(v, &end, 10);  // Convert string to long
    if (end==v) return 0;           // No valid conversion occurred
    *out = (int)x;
    return 1;
}

// Parses a string as an unsigned integer, returns 1 if successful, 0 otherwise
static int parse_uint(const char *v, unsigned int *out) {
    char *end=NULL;
    unsigned long x = strtoul(v, &end, 10);  // Convert string to unsigned long
    if (end==v) return 0;                     // No valid conversion occurred
    *out = (unsigned int)x;
    return 1;
}

// Parses a string as a float, returns 1 if successful, 0 otherwise
static int parse_float(const char *v, float *out) {
    char *end=NULL;
    float x = strtof(v, &end);  // Convert string to float
    if (end==v) return 0;       // No valid conversion occurred
    *out = x;
    return 1;
}

// Parses a string as a boolean, returns 1 if successful, 0 otherwise
static int parse_bool(const char *v, bool *out) {
    if (!v) return 0;
    // Check for true values
    if (!strcasecmp(v, "true") || !strcasecmp(v, "yes") || !strcmp(v,"1")) { *out=true; return 1; }
    // Check for false values
    if (!strcasecmp(v, "false") || !strcasecmp(v, "no") || !strcmp(v,"0")) { *out=false; return 1; }
    return 0;
}

// Loads configuration from file, returns true on success; populates err buffer on failure
// Loads configuration from file, returns true on success; populates err buffer on failure
bool config_load(const char *path, Config *out, char *err, int err_cap) {
    if (!out) return false;
    // Start with default configuration
    *out = config_defaults();

    // Open and read config file
    FILE *f = fopen(path, "r");
    if (!f) {
        snprintf(err, err_cap, "Could not open config file: %s", path);
        return false;
    }

    // Parse file line by line
    char line[512];
    int lineno=0;
    while (fgets(line, sizeof(line), f)) {
        lineno++;
        // Remove comment portion (from # to end of line)
        char *hash = strchr(line, '#');
        if (hash) *hash = 0;
        trim(line);  // Remove whitespace
        if (line[0]==0) continue;  // Skip empty lines
        // Split line at equals sign
        char *eq = strchr(line, '=');
        if (!eq) {
            snprintf(err, err_cap, "Config parse error line %d: expected key=value", lineno);
            fclose(f);
            return false;
        }
        *eq = 0;  // Null-terminate key
        // Extract and trim key and value strings
        char key[256], val[256];
        // Copy with explicit bounds to avoid -Wformat-truncation warnings.
        snprintf(key, sizeof(key), "%.*s", (int)sizeof(key) - 1, line);
        snprintf(val, sizeof(val), "%.*s", (int)sizeof(val) - 1, eq+1);
        trim(key);
        trim(val);

        // Parse each configuration key-value pair
        int ok = 1;
        if (!strcmp(key, "maze_w")) ok = parse_int(val, &out->maze_w);
        else if (!strcmp(key, "maze_h")) ok = parse_int(val, &out->maze_h);
        else if (!strcmp(key, "obstacle_density")) ok = parse_float(val, &out->obstacle_density);
        else if (!strcmp(key, "banana_density")) ok = parse_float(val, &out->banana_density);
        else if (!strcmp(key, "max_bananas_per_cell")) ok = parse_int(val, &out->max_bananas_per_cell);

        else if (!strcmp(key, "family_count")) ok = parse_int(val, &out->family_count);
        else if (!strcmp(key, "females_per_family")) ok = parse_int(val, &out->females_per_family);
        else if (!strcmp(key, "babies_per_family")) ok = parse_int(val, &out->babies_per_family);

        else if (!strcmp(key, "female_quota")) ok = parse_int(val, &out->female_quota);
        else if (!strcmp(key, "female_energy_max")) ok = parse_int(val, &out->female_energy_max);
        else if (!strcmp(key, "female_energy_low")) ok = parse_int(val, &out->female_energy_low);
        else if (!strcmp(key, "female_rest_ms")) ok = parse_int(val, &out->female_rest_ms);
        else if (!strcmp(key, "female_step_ms")) ok = parse_int(val, &out->female_step_ms);

        else if (!strcmp(key, "female_sense_radius")) ok = parse_int(val, &out->female_sense_radius);
        else if (!strcmp(key, "astar_unknown_cost")) ok = parse_int(val, &out->astar_unknown_cost);
        else if (!strcmp(key, "female_bump_penalty")) ok = parse_int(val, &out->female_bump_penalty);

        else if (!strcmp(key, "male_energy_max")) ok = parse_int(val, &out->male_energy_max);
        else if (!strcmp(key, "male_energy_low_withdraw")) ok = parse_int(val, &out->male_energy_low_withdraw);
        else if (!strcmp(key, "male_tick_ms")) ok = parse_int(val, &out->male_tick_ms);

        else if (!strcmp(key, "female_fight_prob_base")) ok = parse_float(val, &out->female_fight_prob_base);
        else if (!strcmp(key, "female_fight_prob_per_banana")) ok = parse_float(val, &out->female_fight_prob_per_banana);

        else if (!strcmp(key, "male_fight_prob_base")) ok = parse_float(val, &out->male_fight_prob_base);
        else if (!strcmp(key, "male_fight_prob_per_banana")) ok = parse_float(val, &out->male_fight_prob_per_banana);

        else if (!strcmp(key, "baby_step_ms")) ok = parse_int(val, &out->baby_step_ms);
        else if (!strcmp(key, "baby_steal_max")) ok = parse_int(val, &out->baby_steal_max);
        else if (!strcmp(key, "baby_eat_prob")) ok = parse_float(val, &out->baby_eat_prob);

        else if (!strcmp(key, "stop_withdrawn_families")) ok = parse_int(val, &out->stop_withdrawn_families);
        else if (!strcmp(key, "stop_family_basket_bananas")) ok = parse_int(val, &out->stop_family_basket_bananas);
        else if (!strcmp(key, "stop_baby_eaten_bananas")) ok = parse_int(val, &out->stop_baby_eaten_bananas);
        else if (!strcmp(key, "stop_time_seconds")) ok = parse_int(val, &out->stop_time_seconds);

        else if (!strcmp(key, "rng_seed")) ok = parse_uint(val, &out->rng_seed);
        else if (!strcmp(key, "hud_width")) ok = parse_float(val, &out->hud_width);
        else if (!strcmp(key, "male_fight_viz_size")) ok = parse_float(val, &out->male_fight_viz_size);
        else if (!strcmp(key, "male_fight_viz_sep")) ok = parse_float(val, &out->male_fight_viz_sep);
        else if (!strcmp(key, "show_debug")) ok = parse_bool(val, &out->show_debug);
        else {
            snprintf(err, err_cap, "Unknown key '%s' on line %d", key, lineno);
            fclose(f);
            return false;
        }

        // Check if parsing was successful
        if (!ok) {
            snprintf(err, err_cap, "Invalid value for key '%s' on line %d", key, lineno);
            fclose(f);
            return false;
        }
    }

    fclose(f);
    // Ensure certain values are within acceptable ranges
    // Clamp minimum values for important parameters
    if (out->maze_w < 10) out->maze_w = 10;
    if (out->maze_h < 10) out->maze_h = 10;
    if (out->family_count < 1) out->family_count = 1;
    if (out->females_per_family < 1) out->females_per_family = 1;
    if (out->babies_per_family < 0) out->babies_per_family = 0;
    return true;
}

