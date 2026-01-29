#ifndef MAZE_H
#define MAZE_H

#include <stdbool.h>

typedef struct {
    int w, h;
    unsigned char *wall; // 0/1
    int *bananas;        // bananas count per cell
} Maze;

bool maze_init(Maze *m, int w, int h);
void maze_free(Maze *m);
void maze_randomize(Maze *m, float obstacle_density, float banana_density, int max_bananas, unsigned int *seed);

static inline int maze_idx(const Maze *m, int x, int y) { return y * m->w + x; }
static inline bool maze_in(const Maze *m, int x, int y) { return x >=0 && y>=0 && x < m->w && y < m->h; }

// Breadth-first flood fill from (sx,sy) to compute distance-to-source.
// dist is an array of length w*h. Unreachable = -1.
void maze_flood_fill_dist(const Maze *m, int sx, int sy, int *dist);

#endif
