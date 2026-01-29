#include "config.h"
#include "sim.h"
#include "render.h"

#include "gl_compat.h"
#include <stdio.h>
#include <stdlib.h>

// Global simulation state
static Simulation g_sim;

// OpenGL callback for rendering the display
static void on_display(void) { render_gl_display(); }
// OpenGL callback for window reshape events
static void on_reshape(int w, int h) { render_gl_reshape(w,h); }

// Main entry point: initializes simulation, loads config, and runs OpenGL display loop
// Main entry point: initializes simulation, loads config, and runs OpenGL display loop
int main(int argc, char **argv) {
    // Use provided config file or default to "config.txt"
    const char *cfg_path = (argc >= 2) ? argv[1] : "config.txt";

    // Load configuration from file
    Config cfg;
    char err[256];
    if (!config_load(cfg_path, &cfg, err, (int)sizeof(err))) {
        fprintf(stderr, "[config] %s\n", err);
        fprintf(stderr, "Using defaults instead.\n");
        cfg = config_defaults();  // Fall back to default parameters
    }

    // Initialize simulation with loaded configuration
    if (!sim_init(&g_sim, &cfg, err, (int)sizeof(err))) {
        fprintf(stderr, "[sim_init] %s\n", err);
        return 1;
    }

    // Start simulation background threads
    sim_start(&g_sim);

    // Initialize GLUT and OpenGL for rendering
    glutInit(&argc, argv);
    // Configure display mode with double buffering and multisampling for smooth graphics
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_MULTISAMPLE);
    glutInitWindowSize(1400, 900);
    glutCreateWindow("Apes Collecting Bananas - Maze Simulation");

    // Initialize OpenGL rendering
    render_gl_init(&g_sim, 1400, 900);

    // Register GLUT callbacks for display, input, and timing
    glutDisplayFunc(on_display);
    glutReshapeFunc(on_reshape);
    glutKeyboardFunc(render_gl_keyboard);
    glutSpecialFunc(render_gl_special);
    glutTimerFunc(16, render_gl_timer, 0);  // 16ms timer (~60 FPS)

    // Start the OpenGL event loop
    glutMainLoop();

    // Clean up simulation and free resources
    sim_join_and_destroy(&g_sim);

    return 0;
}

