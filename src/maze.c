#include "maze.h"
#include "util.h"
#include <stdlib.h>
#include <string.h>

// Initializes a maze structure with given width and height; returns true on success
// Initializes a maze structure with given width and height; returns true on success
bool maze_init(Maze *m, int w, int h) {
    if (!m || w<=0 || h<=0) return false;
    // Store dimensions
    m->w = w; m->h = h;
    // Allocate memory for wall grid and banana counters
    m->wall = (unsigned char*)calloc((size_t)w*(size_t)h, 1);
    m->bananas = (int*)calloc((size_t)w*(size_t)h, sizeof(int));
    // Check for allocation failure
    if (!m->wall || !m->bananas) {
        free(m->wall);
        free(m->bananas);
        m->wall=NULL;
        m->bananas=NULL;
        return false;
    }
    return true;
}

// Frees all allocated memory for a maze
// Frees all allocated memory for a maze
void maze_free(Maze *m) {
    if (!m) return;
    free(m->wall);
    free(m->bananas);
    m->wall=NULL;
    m->bananas=NULL;
    m->w=0;
    m->h=0;
}

// Randomly generates maze layout with obstacles and banana distribution
// Randomly generates maze layout with obstacles and banana distribution
void maze_randomize(Maze *m, float obstacle_density, float banana_density, int max_bananas, unsigned int *seed) {
    if (!m || !m->wall || !m->bananas) return;
    // Clamp parameters to valid ranges
    obstacle_density = clampf(obstacle_density, 0.0f, 0.75f);
    banana_density = clampf(banana_density, 0.0f, 0.9f);
    if (max_bananas < 1) max_bananas = 1;

    int w = m->w, h = m->h;
    // Clear all walls and bananas from maze
    memset(m->wall, 0, (size_t)w*(size_t)h);
    memset(m->bananas, 0, (size_t)w*(size_t)h*sizeof(int));

    // Generate obstacles with entrance (0,0) guaranteed clear
    for (int y=0; y<h; y++) {
        for (int x=0; x<w; x++) {
            int i = maze_idx(m,x,y);
            // Ensure entrance at (0,0) is always free
            if ((x==0 && y==0)) { m->wall[i]=0; continue; }
            // Keep borders mostly clear for better visuals
            float border_bonus = (x==0 || y==0 || x==w-1 || y==h-1) ? 0.5f : 1.0f;
            float p = obstacle_density * border_bonus;
            if (frand01(seed) < p) m->wall[i] = 1;  // Place wall randomly
        }
    }

    // Distribute bananas randomly on free cells (not on walls or entrance)
    for (int y=0; y<h; y++) {
        for (int x=0; x<w; x++) {
            int i = maze_idx(m,x,y);
            if (m->wall[i]) continue;          // Skip walls
            if ((x==0 && y==0)) continue;      // Skip entrance
            if (frand01(seed) < banana_density) {
                // Place random number of bananas in this cell
                m->bananas[i] = irand_range(seed, 1, max_bananas);
            }
        }
    }
}

// Computes shortest path distances from (sx, sy) to all maze cells using BFS
// Computes shortest path distances from (sx, sy) to all maze cells using BFS
void maze_flood_fill_dist(const Maze *m, int sx, int sy, int *dist) {
    if (!m || !dist) return;
    int n = m->w * m->h;
    // Initialize all distances to -1 (unvisited)
    for (int i=0; i<n; i++) dist[i] = -1;
    if (!maze_in(m,sx,sy)) return;
    // Check that starting position is valid
    int s = maze_idx(m,sx,sy);
    if (m->wall[s]) return;  // Start must be on a free cell

    // Allocate queue for BFS traversal
    int *q = (int*)malloc((size_t)n * sizeof(int));
    int qh=0, qt=0;  // Queue head and tail pointers
    q[qt++] = s;
    dist[s] = 0;    // Start position has distance 0

    // Breadth-first search to compute distances to all reachable cells
    while (qh < qt) {
        int idx = q[qh++];
        // Convert index to coordinates
        int x = idx % m->w;
        int y = idx / m->w;
        int d = dist[idx];
        // Check all four cardinal directions
        const int dx[4]={1,-1,0,0};
        const int dy[4]={0,0,1,-1};
        for (int k=0;k<4;k++) {
            int nx=x+dx[k], ny=y+dy[k];
            if (!maze_in(m,nx,ny)) continue;           // Check bounds
            int ni = maze_idx(m,nx,ny);
            if (m->wall[ni]) continue;                 // Skip walls
            if (dist[ni] != -1) continue;              // Skip already visited
            // Update distance and add to queue
            dist[ni] = d + 1;
            q[qt++] = ni;
        }
    }

    // Free temporary queue
    free(q);
}

