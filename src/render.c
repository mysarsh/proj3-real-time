#include "render.h"
#include "gl_compat.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "util.h"


//drawing the maze walls and floor tiles
//rendering ape characters (males and females) with animated sprites
//displaying bananas scattered throughout the maze
//showing the HUD (Heads-Up Display) with simulation statistics
//rendering fight visualizations between competing ape families
//implementing camera controls (zoom and pan) for user navigation
//managing OpenGL initialization and display callbacks 
//the rendering uses 2D OpenGL with orthographic projection and supports
//interactive features like grid toggle, HUD toggle, and real-time camera movement.



static Simulation *g_sim = NULL;//Global simulation pointer --> shared reference to the active simulation state

//CAMERA AND VIEW CONTROLS
static float g_zoom = 1.0f;//Magnification level --> controls how much of the maze is visible (0.6 to 2.5)


//Horizontal and vertical offset for camera position (in maze cells)
static float g_pan_x = 0.0f;
static float g_pan_y = 0.0f;

static int g_show_grid = 1;//Toggle flag to show/hide the grid lines overlaid on maze cells


static int g_show_hud = 1;//Toggle flag to show/hide the HUD panel with simulation stats


//HUD UPDATE THROTTLING
//The HUD text is only updated periodically to avoid flickering and reduce
//CPU load. These values control the update frequency and cache intermediate values.

static int g_hud_update_interval = 10;// Number of frames between HUD text updates (~6 updates/sec at 60 FPS)


static int g_hud_frame_counter = 0;//Current frame count within the update interval


//Cached statistics that are updated only once per interval to prevent blinking
static int g_cached_family_count = 0;
static int g_cached_withdrawn = 0;
static int g_cached_max_basket = 0;
static int g_cached_stop_basket = 0;
static int g_cached_max_eaten = 0;
static int g_cached_stop_eaten = 0;

//this function Generate a unique, bright color for a family ID
//Assigns a consistent, visually distinct color to each ape family.
//This helps players easily identify different families on the screen.
//How it works: Uses a deterministic hash function (multiplying by a large prime)
//to generate reproducible RGB values from the family ID, ensuring the same family always gets the same color.
//
// Parameters:
//   family_id: The ID of the family (0-based index)
//   r, g, b:   Output pointers for the red, green, blue color components (0.0-1.0)
//
static void family_color(int family_id, float *r, float *g, float *b) {
    //Use a deterministic hash to generate bright colors from family ID 
    unsigned int x = (unsigned int)(family_id + 1) * 2654435761u;
    *r = 0.20f + 0.80f * ((x & 0xFF) / 255.0f);
    *g = 0.20f + 0.80f * (((x >> 8) & 0xFF) / 255.0f);
    *b = 0.20f + 0.80f * (((x >> 16) & 0xFF) / 255.0f);
}

//this function Draw small text at the given position
// Renders text using a small 8x13 bitmap font. Used for details and data in the HUD and fight information displays.
//
// Parameters:
//   x, y: Screen coordinates where text should be drawn
//   s:    String to render (null-terminated)
//
static void draw_text(float x, float y, const char *s) {
    glRasterPos2f(x, y);
    for (const char *p = s; *p; p++) glutBitmapCharacter(GLUT_BITMAP_8_BY_13, *p);
}

//this functon Draw medium-sized text at the given position
//Renders text using a medium 9x15 bitmap font. Used for HUD section headers, family information, and fight statistics.
//
// Parameters:
//   x, y: Screen coordinates where text should be drawn
//   s:    String to render (null-terminated)
//
static void draw_text_big(float x, float y, const char *s) {
    glRasterPos2f(x, y);
    for (const char *p = s; *p; p++) glutBitmapCharacter(GLUT_BITMAP_9_BY_15, *p);
}

//this function Draw large text for titles and prominent messages
//Renders text using a large Helvetica 18-point bitmap font.
//Used for main titles, fight announcements, and simulation status.
//
// Parameters:
//   x, y: Screen coordinates where text should be drawn
//   s:    String to render (null-terminated)
//
static void draw_text_huge(float x, float y, const char *s) {
    glRasterPos2f(x, y);
    for (const char *p = s; *p; p++) glutBitmapCharacter(GLUT_BITMAP_HELVETICA_18, *p);
}

//this function Draw a filled circle at the given position
//Renders a solid filled circle using triangle fan geometry.
//Used for drawing ape bodies, banana fruits, shadows, and highlights.
//
// Parameters:
//   cx, cy:   Center coordinates of the circle
//   rad:      Radius of the circle
//   segments: Number of triangles to use (higher = smoother circle)
//
static void draw_circle(float cx, float cy, float rad, int segments) {
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    for (int i = 0; i <= segments; i++) {
        float a = (float)i * 6.2831853f / (float)segments;
        glVertex2f(cx + rad * cosf(a), cy + rad * sinf(a));
    }
    glEnd();
}

//this function Draw a circular ring (donut shape) at the given position
//Renders a ring-shaped stroke around an ape to indicate energy level.
//The ring color changes based on the ape's energy (green=full, red=low).
//
// Parameters:
//   cx, cy:     Center coordinates of the ring
//   rad:        Inner radius of the ring
//   thickness:  Thickness of the ring stroke
//   segments:   Number of triangles to use (higher = smoother ring)
//
static void draw_ring(float cx, float cy, float rad, float thickness, int segments) {
    float r0 = rad;
    float r1 = rad + thickness;
    glBegin(GL_TRIANGLE_STRIP);
    for (int i = 0; i <= segments; i++) {
        float a = (float)i * 6.2831853f / (float)segments;
        float cs = cosf(a), sn = sinf(a);
        glVertex2f(cx + r0 * cs, cy + r0 * sn);
        glVertex2f(cx + r1 * cs, cy + r1 * sn);
    }
    glEnd();
}

//this function Draw a rectangle with rounded corners
//Renders a filled rectangle with rounded corners, used for HUD panels,
//fight visualizations, and UI elements. The rounded corners improve
//the visual appearance of the interface.
// 
// Parameters:
//   x, y:  Bottom-left corner coordinates
//   w, h:  Width and height of the rectangle
//   r:     Radius of the rounded corners
//   seg:   Number of segments per corner (higher = smoother curves)

static void draw_rounded_rect(float x, float y, float w, float h, float r, int seg) {
    //(x,y) is the bottom-left corner
    //If radius is very small, just draw a normal rectangle without rounded corners
    if (r < 0.001f) {
        glBegin(GL_QUADS);
        glVertex2f(x, y);
        glVertex2f(x + w, y);
        glVertex2f(x + w, y + h);
        glVertex2f(x, y + h);
        glEnd();
        return;
    }
    //Ensure corner radius doesn't exceed half the width or height
    if (r > w * 0.5f) r = w * 0.5f;
    if (r > h * 0.5f) r = h * 0.5f;

    // Draw the main rectangular body (center section with cut corners)
    // This creates the base rectangle, leaving space for rounded corners
    glBegin(GL_QUADS);
    // Top and bottom horizontal bars
    glVertex2f(x + r, y);
    glVertex2f(x + w - r, y);
    glVertex2f(x + w - r, y + h);
    glVertex2f(x + r, y + h);

    // Left and right vertical bars
    glVertex2f(x, y + r);
    glVertex2f(x + r, y + r);
    glVertex2f(x + r, y + h - r);
    glVertex2f(x, y + h - r);

    glVertex2f(x + w - r, y + r);
    glVertex2f(x + w, y + r);
    glVertex2f(x + w, y + h - r);
    glVertex2f(x + w - r, y + h - r);
    glEnd();

    // Draw the four rounded corners using circular arcs (triangle fan approach)
    // Each corner is a quarter-circle that connects the straight edges
    const float twoPi = 6.2831853f;
    for (int c = 0; c < 4; c++) {
        // Calculate corner center position based on which corner (0=bottom-left, 1=bottom-right, 2=top-right, 3=top-left)
        float cx = (c == 0 || c == 3) ? (x + r) : (x + w - r);
        float cy = (c == 0 || c == 1) ? (y + r) : (y + h - r);
        // Calculate start and end angles for the arc based on corner position
        // Each corner covers exactly 90 degrees (twoPi * 0.25f = quarter circle)
        float a0 = (c == 0) ? twoPi * 0.5f : (c == 1) ? 0.0f : (c == 2) ? twoPi * 1.5f : twoPi;
        float a1 = a0 + twoPi * 0.25f;  // Each corner is a quarter-circle (90 degree arc)
        // Draw corner arc as a triangle fan radiating from corner center
        // This fills the curved region smoothly by creating triangles along the arc
        glBegin(GL_TRIANGLE_FAN);
        glVertex2f(cx, cy);  // Center of the corner circle (apex of fan)
        for (int i = 0; i <= seg; i++) {
            float t = (float)i / (float)seg;  // Interpolation parameter (0.0 to 1.0)
            float a = a0 + (a1 - a0) * t;  // Current angle for this segment of the arc
            glVertex2f(cx + r * cosf(a), cy + r * sinf(a));  // Point on the arc circumference
        }
        glEnd();
    }
}

// draw_banana_bunch - Draw a bunch of bananas with visual quantity indicator
// 
// Purpose: Renders a visually appealing cluster of bananas at a maze location.
//          The number of visible bananas and their arrangement changes based on
//          the actual quantity, giving players a visual estimate of the resource.
// 
// How it works: More bananas = more individual fruit items drawn; also uses
//              spread and intensity to show quantity visually.
// 
// Parameters:
//   cx, cy:      Center coordinates where the bunch is drawn
//   s:           Size scale factor
//   amount:      Current number of bananas
//   max_amount:  Maximum bananas per cell (for scaling the visual representation)
static void draw_banana_bunch(float cx, float cy, float s, int amount, int max_amount) {
    // Calculate how full the banana bunch is (0.0 = empty, 1.0 = full)
    // This normalized value drives visual changes in the bunch appearance
    float intensity = (float)amount / (float)max_amount;
    intensity = clampf(intensity, 0.0f, 1.0f);

    // More bananas are drawn when there are more to display
    // Intensity increases from 3 bananas (empty) to 8 bananas (full)
    int n = 3 + (int)(5.0f * intensity);
    float base = 0.10f + 0.08f * intensity;  // Banana size increases with quantity
    float spread = 0.22f + 0.18f * intensity;  // Spacing between bananas increases with quantity

    // Draw shadow beneath the bunch for depth perception and visual grounding
    glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
    draw_circle(cx, cy - 0.22f * s, 0.28f * s, 16);

    // Draw individual banana fruits arranged in a curved bunch pattern
    for (int i = 0; i < n; i++) {
        // Position each banana in a smooth curved arc pattern
        float t = (n == 1) ? 0.5f : ((float)i / (float)(n - 1));
        float ox = (t - 0.5f) * spread * s;  // Horizontal offset from center (ranges from -spread/2 to +spread/2)
        float oy = (0.06f + 0.10f * fabsf(t - 0.5f)) * s;  // Vertical offset (parabolic arc: higher at edges, lower in middle)
        float r = base * s;  // Radius of this banana fruit
        
        // Draw banana body in bright yellow-gold color
        glColor4f(0.98f, 0.90f, 0.20f, 1.0f);
        draw_circle(cx + ox, cy + oy, r, 14);
        
        // Draw bright highlight on banana for shine/gloss effect
        // Positioned slightly up and left for natural light reflection
        glColor4f(1.0f, 0.97f, 0.55f, 0.85f);
        draw_circle(cx + ox - 0.03f * s, cy + oy + 0.03f * s, r * 0.55f, 12);
        
        // Draw dark tip of banana (the stem/crown part)
        glColor4f(0.35f, 0.22f, 0.05f, 1.0f);
        draw_circle(cx + ox + 0.06f * s, cy + oy - 0.02f * s, r * 0.18f, 10);
    }

    // Draw the stem holding the bunch together (connecting point at top)
    glColor4f(0.25f, 0.18f, 0.06f, 1.0f);
    glBegin(GL_QUADS);
    glVertex2f(cx - 0.03f * s, cy + 0.22f * s);
    glVertex2f(cx + 0.03f * s, cy + 0.22f * s);
    glVertex2f(cx + 0.06f * s, cy + 0.30f * s);
    glVertex2f(cx - 0.00f * s, cy + 0.30f * s);
    glEnd();
}

// draw_wall_tile - Draw a single maze wall tile with stone/brick appearance
// 
// Purpose: Renders one wall tile in the maze using layered rectangles and
//          crack patterns to give it a 3D stone/brick appearance.
// 
// Parameters:
//   x, y: Grid coordinates of the wall tile
static void draw_wall_tile(float x, float y) {
    // Create a brick/stone look using inset quads and crack patterns
    // Outer dark layer (the main body of the wall)
    glColor4f(0.16f, 0.16f, 0.18f, 1.0f);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + 1.0f, y);
    glVertex2f(x + 1.0f, y + 1.0f);
    glVertex2f(x, y + 1.0f);
    glEnd();

    // Inner lighter layer (the main visible face of the brick)
    glColor4f(0.20f, 0.20f, 0.22f, 1.0f);
    glBegin(GL_QUADS);
    glVertex2f(x + 0.06f, y + 0.06f);
    glVertex2f(x + 0.94f, y + 0.06f);
    glVertex2f(x + 0.94f, y + 0.94f);
    glVertex2f(x + 0.06f, y + 0.94f);
    glEnd();

    // Draw dark cracks/lines across the brick for texture (vertical and horizontal)
    glColor4f(0.12f, 0.12f, 0.14f, 0.90f);
    glBegin(GL_LINES);
    glVertex2f(x + 0.12f, y + 0.55f);
    glVertex2f(x + 0.88f, y + 0.55f);
    glVertex2f(x + 0.42f, y + 0.12f);
    glVertex2f(x + 0.42f, y + 0.88f);
    glEnd();
}

// draw_floor_tile - Draw a single maze floor tile with subtle variation
// 
// Purpose: Renders floor tiles with procedural noise patterns (no textures).
//          This creates visual variation without using texture maps, making
//          the floor less visually monotonous.
// 
// Parameters:
//   x, y:  Screen coordinates for this tile
//   gx, gy: Grid coordinates (used for noise calculation)
static void draw_floor_tile(float x, float y, int gx, int gy) {
    // Generate soft noise/checker pattern without textures
    // Uses grid coordinates to create a pseudo-random but deterministic pattern
    float v = ((gx * 17 + gy * 31) & 7) / 7.0f;
    float base = 0.09f + 0.05f * v;  // Vary the base brightness slightly based on noise value
    glColor4f(base, base, base + 0.01f, 1.0f);
    glBegin(GL_QUADS);
    glVertex2f(x, y);
    glVertex2f(x + 1.0f, y);
    glVertex2f(x + 1.0f, y + 1.0f);
    glVertex2f(x, y + 1.0f);
    glEnd();
}

//
// draw_ape_icon - Draw an animated ape character sprite
// 
// Purpose: Renders a stylized ape character with body, head, arms, ears, eyes,
//          and indicators for energy level and carry capacity. Apes are color-coded
//          by family and their visual appearance changes based on state.
// 
// Visual elements:
//  - Shadow beneath the ape
//  - Body and head colored by family
//  - Face highlight for shine
//  - Arms and ears
//  - Eyes
//  - Energy ring (green when full, red when low)
//  - Carry bar (banana capacity indicator)
//  - State indicators (Zz for resting, arrow for returning)
// 
// Parameters:
//   cx, cy:      Center coordinates for the ape
//   s:           Size scale factor
//   r, g, b:     RGB color components (from family_color)
//   state:       Current state (FEMALE_RESTING, FEMALE_RETURNING, etc.)
//   energy01:    Energy level normalized to 0.0-1.0
//   carry01:     Carry capacity normalized to 0.0-1.0
//
static void draw_ape_icon(float cx, float cy, float s, float r, float g, float b, int state, float energy01, float carry01) {
    // Draw shadow beneath the ape for depth perception
    glColor4f(0.0f, 0.0f, 0.0f, 0.22f);
    draw_circle(cx, cy - 0.28f * s, 0.36f * s, 18);

    // Draw main body (torso) - darker shade of family color for shadowing effect
    glColor4f(r * 0.65f, g * 0.65f, b * 0.65f, 1.0f);
    draw_circle(cx, cy, 0.30f * s, 18);
    
    // Draw head - bright family color to make it stand out and identify family
    glColor4f(r, g, b, 1.0f);
    draw_circle(cx, cy + 0.24f * s, 0.22f * s, 18);
    
    // Draw highlight on face for shine/depth effect (makes face look round and glossy)
    glColor4f(1.0f, 1.0f, 1.0f, 0.10f);
    draw_circle(cx - 0.05f * s, cy + 0.28f * s, 0.16f * s, 16);

    // Draw both arms (left and right) using rectangles
    glColor4f(r * 0.55f, g * 0.55f, b * 0.55f, 1.0f);
    glBegin(GL_QUADS);
    // Left arm - extends to the left side
    glVertex2f(cx - 0.42f * s, cy + 0.02f * s);
    glVertex2f(cx - 0.18f * s, cy + 0.02f * s);
    glVertex2f(cx - 0.18f * s, cy + 0.12f * s);
    glVertex2f(cx - 0.42f * s, cy + 0.12f * s);

    // Right arm - extends to the right side
    glVertex2f(cx + 0.18f * s, cy + 0.02f * s);
    glVertex2f(cx + 0.42f * s, cy + 0.02f * s);
    glVertex2f(cx + 0.42f * s, cy + 0.12f * s);
    glVertex2f(cx + 0.18f * s, cy + 0.12f * s);
    glEnd();

    // Draw ears (left and right) positioned at top of head
    glColor4f(r * 0.85f, g * 0.85f, b * 0.85f, 1.0f);
    draw_circle(cx - 0.20f * s, cy + 0.30f * s, 0.08f * s, 14);
    draw_circle(cx + 0.20f * s, cy + 0.30f * s, 0.08f * s, 14);

    // Draw eyes - simple dark circles on the face
    glColor4f(0.05f, 0.05f, 0.06f, 1.0f);
    draw_circle(cx - 0.07f * s, cy + 0.28f * s, 0.03f * s, 10);
    draw_circle(cx + 0.07f * s, cy + 0.28f * s, 0.03f * s, 10);

    // Draw energy ring around the ape - color indicates energy level
    // Green = high energy, Red = low energy, providing visual health feedback
    float er = 0.10f + 0.90f * (1.0f - energy01);  // Red increases as energy decreases
    float eg = 0.15f + 0.85f * (energy01);  // Green decreases as energy decreases
    float eb = 0.10f;  // Blue stays relatively constant
    glColor4f(er, eg, eb, 0.90f);
    draw_ring(cx, cy, 0.42f * s, 0.06f * s, 22);

    // Draw carry bar showing banana capacity
    // Only drawn if carrying any bananas (carry01 > 0)
    if (carry01 > 0.001f) {
        float bw = 0.64f * s;  // Bar width (full width)
        float bh = 0.08f * s;  // Bar height (thin bar)
        float bx = cx - bw * 0.5f;  // Bar X position (centered under ape)
        float by = cy - 0.52f * s;  // Bar Y position (above ape head)
        // Draw bar filled to carry capacity (width scales with carry01)
        glColor4f(0.98f, 0.90f, 0.22f, 0.95f);  // Yellow/gold banana color
        draw_rounded_rect(bx, by, bw * carry01, bh, 0.03f * s, 10);
        // Draw highlight on carry bar for shine effect
        glColor4f(1.0f, 1.0f, 1.0f, 0.25f);
        draw_rounded_rect(bx, by + 0.015f * s, bw * carry01, bh * 0.45f, 0.03f * s, 10);
    }

    // Draw state indicator above ape's head
    if (state == FEMALE_RESTING) {
        // Resting state - show "Zz" (sleeping indicator for visual clarity)
        glColor4f(0.85f, 0.85f, 0.95f, 0.90f);
        draw_text(cx - 0.12f * s, cy + 0.62f * s, "Zz");
    } else if (state == FEMALE_RETURNING) {
        // Returning state - show upward arrow (indicates returning to family)
        glColor4f(0.70f, 0.92f, 1.0f, 0.90f);
        glBegin(GL_TRIANGLES);
        glVertex2f(cx, cy + 0.62f * s);  // Arrow tip (pointing up)
        glVertex2f(cx - 0.10f * s, cy + 0.48f * s);  // Left base corner
        glVertex2f(cx + 0.10f * s, cy + 0.48f * s);  // Right base corner
        glEnd();
    }
}

// clamp_camera - Adjust camera position and zoom to keep view within bounds
// 
// Purpose: Ensures the camera never pans or zooms in ways that would show
//          areas outside the maze. This function is called after any camera
//          movement to enforce boundary constraints.
// 
// How it works: Calculates the visible view area based on zoom level and
//              adjusts pan values to keep the maze centered without leaving gaps.
static void clamp_camera(void) {
    if (!g_sim) return;
    int mw = g_sim->maze.w;
    int mh = g_sim->maze.h;
    // Get HUD width if it's visible (adds to the width of the viewable area)
    float hud_w = (g_show_hud && g_sim) ? g_sim->cfg.hud_width : 0.0f;

    // Ensure zoom stays within reasonable limits (not too zoomed in/out)
    g_zoom = clampf(g_zoom, 0.60f, 2.50f);

    // Calculate the visible area dimensions in world space (maze cells)
    // If zoomed out, we see more; if zoomed in, we see less
    float view_w = ((float)mw + hud_w) / g_zoom;
    float view_h = ((float)mh) / g_zoom;

    // Calculate max pan values to prevent scrolling past maze boundaries
    // These represent the furthest the camera can pan while still showing the maze edge
    float max_x = (float)mw + hud_w - view_w;
    float max_y = (float)mh - view_h;
    // If view is larger than maze, center it instead of allowing negative pan
    if (max_x < 0.0f) max_x = 0.0f;
    if (max_y < 0.0f) max_y = 0.0f;

    // Clamp pan values to valid range (prevents showing black areas outside maze)
    g_pan_x = clampf(g_pan_x, 0.0f, max_x);
    g_pan_y = clampf(g_pan_y, 0.0f, max_y);
}

//
// render_gl_init - Initialize OpenGL rendering system
// 
// Purpose: Sets up OpenGL state for the entire simulation visualization.
//          This is called once at startup to configure rendering parameters.
// 
// Configuration includes:
//  - Disable depth testing (2D rendering doesn't need it)
//  - Set background color to dark gray
//  - Enable blending for transparency
//  - Enable anti-aliasing for smooth lines and polygons
// 
// Parameters:
//   sim:    Pointer to the simulation state
//   win_w:  Window width (unused in this implementation)
//   win_h:  Window height (unused in this implementation)
//
void render_gl_init(Simulation *sim, int win_w, int win_h) {
    (void)win_w;
    (void)win_h;
    g_sim = sim;

    // Disable depth testing since we're doing 2D rendering (no 3D perspective needed)
    glDisable(GL_DEPTH_TEST);
    // Set background color to dark gray for the maze background
    glClearColor(0.05f, 0.05f, 0.06f, 1.0f);

    // Enable smooth/pretty 2D rendering with transparency support
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // Enable anti-aliasing for lines to make them look smooth
    glEnable(GL_LINE_SMOOTH);
    glHint(GL_LINE_SMOOTH_HINT, GL_NICEST);

    // Enable anti-aliasing for filled polygons (mild to avoid artifacts)
    // Note: polygon smoothing can cause artifacts on some drivers; keep it mild
    glEnable(GL_POLYGON_SMOOTH);
    glHint(GL_POLYGON_SMOOTH_HINT, GL_NICEST);

    clamp_camera();
}

// render_gl_reshape - Handle window resize events
// 
// Purpose: Called when the user resizes the window. Updates the OpenGL
//          viewport to match the new window dimensions.
// 
// Parameters:
//   w: New window width in pixels
//   h: New window height in pixels
void render_gl_reshape(int w, int h) {
    (void)w;
    (void)h;
    // Update the OpenGL viewport to match the new window dimensions
    glViewport(0, 0, w, h);
}

// set_ortho - Configure orthographic projection for 2D rendering
// 
// Purpose: Sets up the view matrix to display the correct portion of the maze
//          based on the current zoom and pan settings. Also accounts for the
//          HUD panel position (left or right side of screen).
// 
// How it works: Calculates the visible portion of the maze world and maps it
//              to the OpenGL viewport using orthographic projection.
static void set_ortho(void) {
    int mw = g_sim->maze.w;
    int mh = g_sim->maze.h;

    // Get HUD dimensions and determine which side it's positioned on
    float hud_w = (g_show_hud && g_sim) ? g_sim->cfg.hud_width : 0.0f;
    // HUD is on the left if entrance is in left half of maze, right otherwise
    int hud_left = (g_show_hud && g_sim && g_sim->entrance_x < mw/2) ? 1 : 0;
    
    // Calculate the visible portion of the maze in world coordinates
    float view_w = ((float)mw + hud_w) / g_zoom;
    float view_h = ((float)mh) / g_zoom;

    // Adjust ortho boundary based on HUD position
    // If HUD is on left, offset the left edge left by hud_w so maze appears to shift right
    float left = g_pan_x - (hud_left ? hud_w : 0.0f);
    float bottom = g_pan_y;
    float right = left + view_w;
    float top = bottom + view_h;

    // Set up orthographic projection (2D rendering with no perspective distortion)
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    // Map the visible world area to the screen viewport
    gluOrtho2D(left, right, bottom, top);
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
}

//
// render_gl_display - Main rendering function - draws one complete frame
// 
// Purpose: This is the heart of the visualization system. Called repeatedly by
//          GLUT to render each animation frame. It draws:
//  - Maze walls and floor tiles with optional grid overlay
//  - Bananas scattered throughout the maze
//  - Entrance marker with pulsing animation
//  - Female ape characters with state indicators
//  - HUD panel with simulation statistics and family information
//  - Active fight visualization with animations
//  - Simulation stopped message (if applicable)
// 
// Key Features:
//  - Locks the simulation mutex to safely access shared state
//  - Throttles HUD text updates every N frames to prevent flickering
//  - Uses camera pan/zoom settings to show different portions of the maze
//  - Renders fight details with energy tracking and baby activity
// 
// Performance: HUD text updates are cached and only recalculated every
//             g_hud_update_interval frames to reduce CPU load.
//
void render_gl_display(void) {
    if (!g_sim) return;

    glClear(GL_COLOR_BUFFER_BIT);  // Clear the screen to the background color
    clamp_camera();
    set_ortho();

    pthread_mutex_lock(&g_sim->mu);

    int w = g_sim->maze.w;
    int h = g_sim->maze.h;

    uint64_t tms = now_ms();
    float tsec = (float)tms / 1000.0f;  // Convert milliseconds to seconds for animation calculations
    
    // Increment HUD update frame counter and update cached values periodically
    g_hud_frame_counter++;
    if ((g_hud_frame_counter % g_hud_update_interval) == 0) {
        // Update cached HUD values every N frames to prevent flickering and reduce CPU load
        g_cached_family_count = g_sim->family_count;
        g_cached_withdrawn = g_sim->withdrawn_families;
        g_cached_max_basket = g_sim->max_family_basket;
        g_cached_stop_basket = g_sim->cfg.stop_family_basket_bananas;
        g_cached_max_eaten = g_sim->max_baby_eaten;
        g_cached_stop_eaten = g_sim->cfg.stop_baby_eaten_bananas;
    }

    // ========== RENDER MAZE ==========
    // Draw all maze tiles (walls and floor tiles with bananas)
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            // Convert grid coordinates to screen coordinates (flip Y to match screen coordinate system)
            float fx = (float)x;
            float fy = (float)(h - 1 - y);

            // Draw either wall or floor depending on maze layout
            if (g_sim->maze.wall[idx]) draw_wall_tile(fx, fy);
            else draw_floor_tile(fx, fy, x, y);

            // Draw bananas on non-wall tiles if any are present
            if (!g_sim->maze.wall[idx] && g_sim->maze.bananas[idx] > 0) {
                draw_banana_bunch(fx + 0.50f, fy + 0.50f, 1.0f, g_sim->maze.bananas[idx], g_sim->cfg.max_bananas_per_cell);
            }

            // Draw optional grid overlay to show cell boundaries (for debug/visual reference)
            if (g_show_grid) {
                glColor4f(0.0f, 0.0f, 0.0f, 0.18f);
                glBegin(GL_LINE_LOOP);
                glVertex2f(fx, fy);
                glVertex2f(fx + 1.0f, fy);
                glVertex2f(fx + 1.0f, fy + 1.0f);
                glVertex2f(fx, fy + 1.0f);
                glEnd();
            }
        }
    }

    // ========== RENDER ENTRANCE ==========
    // Draw the glowing entrance marker with pulsing animation
    {
        int ex = g_sim->entrance_x;
        int ey = g_sim->entrance_y;
        float fx = (float)ex;
        float fy = (float)(h - 1 - ey);
        // Calculate pulsing effect using sine wave for smooth breathing animation
        float pulse = 0.35f + 0.25f * sinf(tsec * 2.2f);
        // Draw glowing background with pulsing opacity (breathes in and out)
        glColor4f(0.15f, 0.85f, 0.95f, 0.25f + pulse);
        draw_rounded_rect(fx + 0.10f, fy + 0.10f, 0.80f, 0.80f, 0.18f, 16);
        // Draw entrance border in bright cyan
        glColor4f(0.15f, 0.85f, 0.95f, 0.95f);
        glBegin(GL_LINE_LOOP);
        glVertex2f(fx + 0.12f, fy + 0.12f);
        glVertex2f(fx + 0.88f, fy + 0.12f);
        glVertex2f(fx + 0.88f, fy + 0.88f);
        glVertex2f(fx + 0.12f, fy + 0.88f);
        glEnd();
        // Draw "ENT" label to identify the entrance
        glColor4f(1.0f, 1.0f, 1.0f, 0.85f);
        draw_text(fx + 0.20f, fy + 0.48f, "ENT");
    }

    // ========== RENDER FEMALE APES ==========
    // Draw all female apes with their state indicators and visual effects
    for (int i = 0; i < g_sim->family_count; i++) {
        Family *fam = &g_sim->families[i];
        float r, g, b;
        // Get unique color for this family for visual identification
        family_color(i, &r, &g, &b);

        // Draw all females in this family
        for (int j = 0; j < fam->female_count; j++) {
            Female *fe = &fam->females[j];
            // Skip inactive or off-screen females (not in maze or dead)
            if (!fe->active || fe->x < 0) continue;

            float fx = (float)fe->x + 0.50f;
            float fy = (float)(h - 1 - fe->y) + 0.50f;

            // Show red flashing background if female is currently fighting
            if (fe->fighting) {
                // Flash rate increases with time using sine wave (18 Hz oscillation)
                float flash = 0.25f + 0.20f * sinf(tsec * 18.0f + (float)(i * 7 + j));
                glColor4f(1.0f, 0.35f, 0.35f, flash);
                draw_circle(fx, fy, 0.65f, 16);
            }

            // Add subtle bobbing motion to females for lifelike appearance (walking animation)
            float phase = (float)(i * 17 + j * 31) * 0.35f;  // Unique phase per female for variation
            fy += 0.04f * sinf(tsec * 6.0f + phase);

            // Calculate normalized energy level (0.0 to 1.0)
            float energy01 = (float)fe->energy / (float)(g_sim->cfg.female_energy_max > 0 ? g_sim->cfg.female_energy_max : 1);
            energy01 = clampf(energy01, 0.0f, 1.0f);

            // Calculate normalized carry capacity (0.0 to 1.0)
            float carry01 = (float)fe->carrying / (float)(g_sim->cfg.female_quota > 0 ? g_sim->cfg.female_quota : 1);
            carry01 = clampf(carry01, 0.0f, 1.0f);

            // Adjust color tone based on current state (visual feedback of state)
            float rr = r, gg = g, bb = b;
            if (fe->state == FEMALE_RETURNING) { gg *= 0.85f; bb *= 0.85f; }  // Darker when returning
            if (fe->state == FEMALE_RESTING) { rr *= 0.65f; gg *= 0.65f; bb *= 0.65f; }  // Darker when resting
            if (fe->fighting) { rr = 1.0f; gg = 0.3f; bb = 0.3f; }  // Bright red when fighting

            // Draw the female ape with calculated energy and carry levels
            draw_ape_icon(fx, fy, 1.0f, rr, gg, bb, (int)fe->state, energy01, carry01);
        }
    }

    // ========== RENDER HUD PANEL ==========
    // Display simulation statistics and family information on screen overlay
    if (g_show_hud) {
        // Determine if HUD should be on left or right based on entrance position
        int hud_left_flag = (g_sim && g_sim->entrance_x < w/2) ? 1 : 0;
        float hud_w = (g_show_hud && g_sim) ? g_sim->cfg.hud_width : 0.0f;
        float draw_w = hud_w - 0.70f;
        // Position HUD panel on opposite side from entrance for better visibility
        float hud_left_edge = hud_left_flag ? -(draw_w + 0.25f) : (float)w + 0.25f;
        // X position for text rendering - scales with HUD width to prevent overflow
        float hud_x = hud_left_edge + (draw_w > 0 ? 0.20f : 0.45f);
        float top_y = (float)h - 1.0f;  // Starting Y position (top of panel)

        // Draw HUD panel background - dark semi-transparent rectangle
        glColor4f(0.02f, 0.02f, 0.03f, 0.95f);
        draw_rounded_rect(hud_left_edge, 0.25f, draw_w, (float)h - 0.50f, 0.30f, 18);
        
        // Draw HUD panel border - bright blue accent for visual separation
        glColor4f(0.3f, 0.7f, 0.95f, 0.8f);
        glLineWidth(2.0f);
        glBegin(GL_LINE_LOOP);
        glVertex2f(hud_left_edge + 0.05f, 0.3f);
        glVertex2f(hud_left_edge + draw_w - 0.05f, 0.3f);
        glVertex2f(hud_left_edge + draw_w - 0.05f, (float)h - 0.55f);
        glVertex2f(hud_left_edge + 0.05f, (float)h - 0.55f);
        glEnd();
        glLineWidth(1.0f);
        
        // Always display HUD text (using cached values that update every N frames)
        {
            // Title section
            glColor4f(0.2f, 0.8f, 1.0f, 1.0f);
            draw_text_huge(hud_x, top_y, "SIMULATION");
            top_y -= 1.3f;

            char buf[512];
            
            // === OVERVIEW SECTION ===
            glColor4f(0.5f, 0.9f, 1.0f, 1.0f);
            draw_text_big(hud_x, top_y, "--- OVERVIEW ---");
            top_y -= 0.9f;

            glColor4f(0.9f, 0.9f, 0.9f, 1.0f);
            snprintf(buf, sizeof(buf), "Families: %d", g_cached_family_count);
            draw_text_big(hud_x, top_y, buf);
            top_y -= 0.8f;

            snprintf(buf, sizeof(buf), "Withdrawn: %d", g_cached_withdrawn);
            draw_text_big(hud_x, top_y, buf);
            top_y -= 1.0f;

            // === RESOURCES SECTION ===
            glColor4f(0.5f, 0.9f, 1.0f, 1.0f);
            draw_text_big(hud_x, top_y, "--- RESOURCES ---");
            top_y -= 0.9f;

            glColor4f(1.0f, 0.9f, 0.3f, 1.0f);
            snprintf(buf, sizeof(buf), "Max Basket: %d/%d", g_cached_max_basket, g_cached_stop_basket);
            draw_text_big(hud_x, top_y, buf);
            top_y -= 0.8f;

            glColor4f(1.0f, 0.6f, 0.6f, 1.0f);
            snprintf(buf, sizeof(buf), "Eaten: %d/%d", g_cached_max_eaten, g_cached_stop_eaten);
            draw_text_big(hud_x, top_y, buf);
            top_y -= 1.2f;

            // === FAMILIES SECTION ===
            glColor4f(0.5f, 0.9f, 1.0f, 1.0f);
            draw_text_big(hud_x, top_y, "--- FAMILIES ---");
            top_y -= 0.9f;

            // Per-family lines with stats and fight information
            int fight_pairs[64][2];
            int fight_cnt = 0;
            for (int i = 0; i < g_sim->family_count; i++) {
                Family *fam = &g_sim->families[i];
                float r, g, b;
                family_color(i, &r, &g, &b);

                // Check if any female in this family is fighting
                bool has_female_fight = false;
                for (int j = 0; j < fam->female_count; j++) {
                    if (fam->females[j].fighting) {
                        has_female_fight = true;
                        break;
                    }
                }

                // If male is fighting, collect the pair (only once where opp > i)
                if (fam->male.fighting && fam->male.fight_with >= 0 && fam->male.fight_with < g_sim->family_count && fam->male.fight_with > i) {
                    if (fight_cnt < 64) {
                        fight_pairs[fight_cnt][0] = i;
                        fight_pairs[fight_cnt][1] = fam->male.fight_with;
                        fight_cnt++;
                    }
                }

                // Background highlight (fight flashes) - for male OR female fights
                if (fam->male.fighting || has_female_fight) {
                    float flash = 0.25f + 0.20f * sinf(tsec * 18.0f + (float)i);
                    glColor4f(1.0f, 0.35f, 0.35f, flash);
                    draw_rounded_rect(hud_left_edge + 0.20f, top_y - 0.5f, draw_w - 0.5f, 0.8f, 0.18f, 14);
                }

                // Family name/indicator with color and withdrawal status
                glColor4f(r, g, b, fam->male.withdrawn ? 0.5f : 1.0f);
                snprintf(buf, sizeof(buf), "[FAM %d]", i);
                draw_text_big(hud_x, top_y, buf);
                top_y -= 0.7f;

                // Determine fight status for display
                const char *fight_status = "";
                if (fam->male.withdrawn) fight_status = "WITHDRAWN";
                else if (fam->male.fighting) fight_status = "⚔ MALE FIGHT";
                else if (has_female_fight) fight_status = "⚔ FEMALE FIGHT";

                // Details line with fight status appended
                glColor4f(0.75f, 0.75f, 0.75f, fam->male.withdrawn ? 0.5f : 1.0f);
                if (strlen(fight_status) > 0) {
                    snprintf(buf, sizeof(buf), "Dad-E:%3d  Basket:%3d  Babies:%d  %s", 
                        fam->male.energy, fam->male.basket, fam->baby_count, fight_status);
                } else {
                    snprintf(buf, sizeof(buf), "Dad-E:%3d  Basket:%3d  Babies:%d", 
                        fam->male.energy, fam->male.basket, fam->baby_count);
                }
                draw_text_big(hud_x, top_y, buf);
                top_y -= 0.9f;

                // Stop rendering families if we've run out of space in HUD panel
                if (top_y < 5.5f) {
                    if (i < g_sim->family_count - 1) {
                        glColor4f(0.4f, 0.4f, 0.4f, 0.5f);
                        draw_text_big(hud_x, top_y, "... (more families below)");
                    }
                    break;
                }
            }

            // Show fight summary compactly - only 4 fights max in text format
            if (fight_cnt > 0) {
                top_y -= 0.5f;
                glColor4f(0.5f, 0.9f, 1.0f, 1.0f);
                draw_text_big(hud_x, top_y, "--- ACTIVE FIGHTS ---");
                top_y -= 0.8f;
                
                // Show only up to 4 fights in compact text format
                int fights_to_show = (fight_cnt < 4) ? fight_cnt : 4;
                for (int fi = 0; fi < fights_to_show; fi++) {
                    int a = fight_pairs[fi][0];
                    int b = fight_pairs[fi][1];
                    Family *fa = &g_sim->families[a];
                    Family *fb = &g_sim->families[b];
                    
                    glColor4f(1.0f, 0.7f, 0.2f, 1.0f);
                    snprintf(buf, sizeof(buf), "F%d [%dE] x F%d [%dE]", a, fa->male.energy, b, fb->male.energy);
                    draw_text(hud_x, top_y, buf);
                    top_y -= 0.6f;
                }
                
                // Show count of additional fights that don't fit in display
                if (fight_cnt > 4) {
                    glColor4f(0.6f, 0.6f, 0.6f, 0.8f);
                    snprintf(buf, sizeof(buf), "+%d more fights...", fight_cnt - 4);
                    draw_text(hud_x, top_y, buf);
                }
                
                // Visual fight representation below - only if there's space and not too many fights
                if (fight_cnt <= 2) {
                    top_y -= 1.2f;
                    // Layout fights in rows across the HUD draw area - larger visualization
                    int cols = (int)floorf(draw_w / 4.0f);
                    if (cols < 1) cols = 1;
                    if (cols > fight_cnt) cols = fight_cnt;
                    float item_w = (draw_w - 0.2f * (float)(cols - 1)) / (float)cols;
                    float start_x = hud_left_edge + 0.15f + item_w * 0.5f;
                    float row_h = 1.8f * (g_sim ? g_sim->cfg.male_fight_viz_size * 1.2f : 1.2f) + 0.6f;
                    float fight_y = top_y - 1.5f; // Start just below the summary list

                    // Render each fight as a visual panel with two apes facing off
                    for (int fi = 0; fi < fight_cnt; fi++) {
                        int col = fi % cols;
                        int row = fi / cols;
                        float cx = start_x + col * (item_w + 0.2f);
                        float cy = fight_y - row * (row_h + 0.3f);

                        int a = fight_pairs[fi][0];
                        int b = fight_pairs[fi][1];
                        Family *fa = &g_sim->families[a];
                        Family *fb = &g_sim->families[b];
                        float ra, ga, ba; family_color(a, &ra, &ga, &ba);
                        float rb, gb, bb; family_color(b, &rb, &gb, &bb);

                        float size = 1.4f * (g_sim ? g_sim->cfg.male_fight_viz_size : 1.0f);
                        float sep = (g_sim ? g_sim->cfg.male_fight_viz_sep : 1.0f) * 1.0f;

                        // Draw fight panel background
                        float panel_w = fminf(item_w * 0.92f, draw_w * 0.9f);
                        float panel_h = 1.5f * size;
                        glColor4f(0.08f, 0.08f, 0.12f, 0.85f);
                        draw_rounded_rect(cx - panel_w * 0.5f, cy - panel_h * 0.5f, panel_w, panel_h, 0.15f, 12);

                        // Positions of two fighters - larger apes for visibility
                        float fx = cx - sep * 0.6f;
                        float gx = cx + sep * 0.6f;
                        // Add animation wobble to fighters (punching/attacking motion)
                        float anim = 0.10f * sinf(tsec * 18.0f + (float)fi);
                        draw_ape_icon(fx - anim, cy, size * 0.95f, ra, ga, ba, 0, (float)fa->male.energy / (float)(g_sim->cfg.male_energy_max > 0 ? g_sim->cfg.male_energy_max : 1), 0.0f);
                        draw_ape_icon(gx + anim, cy, size * 0.95f, rb, gb, bb, 0, (float)fb->male.energy / (float)(g_sim->cfg.male_energy_max > 0 ? g_sim->cfg.male_energy_max : 1), 0.0f);

                        // VS label between fighters
                        glColor4f(1.0f, 0.92f, 0.25f, 1.0f);
                        draw_text_big(cx - 0.08f, cy - 0.02f, "VS");
                    }
                }
            }
        }  // End of HUD display block

        // Display active fight details if a fight is currently happening
        uint64_t t = now_ms();
        if (g_sim->active_fight.active && t <= g_sim->active_fight.until_ms) {
            // Removed gray/black box background - text appears directly on HUD
            
            // Title with fight indicator
            glColor4f(1.0f, 0.4f, 0.0f, 1.0f);
            draw_text_huge(hud_x, 4.0f, "⚔ ACTIVE FIGHT ⚔");
            
            // Fight outcome information
            glColor4f(0.8f, 0.9f, 1.0f, 0.95f);
            char buf[512];
            snprintf(buf, sizeof(buf), "%s FIGHT: Family %d WINS vs Family %d",
                     g_sim->active_fight.type, 
                     g_sim->active_fight.winner_id,
                     g_sim->active_fight.loser_id);
            draw_text_big(hud_x, 3.0f, buf);
            
            // Bananas stolen during the fight
            glColor4f(1.0f, 0.8f, 0.2f, 0.95f);
            snprintf(buf, sizeof(buf), "Bananas stolen: %d", g_sim->active_fight.bananas_stolen);
            draw_text_big(hud_x, 2.2f, buf);
            
            // Winner energy change
            glColor4f(0.3f, 1.0f, 0.3f, 0.95f);
            snprintf(buf, sizeof(buf), "Family %d (Winner): Energy %d -> %d (-%d)",
                     g_sim->active_fight.winner_id,
                     g_sim->active_fight.winner_energy_before,
                     g_sim->active_fight.winner_energy_after,
                     g_sim->active_fight.winner_energy_before - g_sim->active_fight.winner_energy_after);
            draw_text(hud_x, 1.4f, buf);
            
            // Loser energy change
            glColor4f(1.0f, 0.3f, 0.3f, 0.95f);
            snprintf(buf, sizeof(buf), "Family %d (Loser): Energy %d -> %d (-%d)",
                     g_sim->active_fight.loser_id,
                     g_sim->active_fight.loser_energy_before,
                     g_sim->active_fight.loser_energy_after,
                     g_sim->active_fight.loser_energy_before - g_sim->active_fight.loser_energy_after);
            draw_text(hud_x, 0.6f, buf);

            // Baby activity section (only shown for male fights)
            if (g_sim->active_fight.is_male_fight) {
                // Total bananas eaten by babies during the fight
                glColor4f(1.0f, 0.6f, 0.0f, 0.95f);
                snprintf(buf, sizeof(buf), "Total eaten by babies: %d", g_sim->active_fight.eaten_during_fight);
                draw_text_big(hud_x, -0.2f, buf);
                
                // Show detailed baby activity summary (which babies ate what)
                if (g_sim->active_fight.baby_activity_count > 0) {
                    float activity_y = -1.0f;
                    glColor4f(0.7f, 0.9f, 1.0f, 0.85f);
                    draw_text(hud_x, activity_y, "Baby Activity Summary:");
                    activity_y -= 0.45f;
                    
                    // List each baby's eating activity during the fight
                    for (int i = 0; i < g_sim->active_fight.baby_activity_count; i++) {
                        BabyActivityDuringFight *activity = &g_sim->active_fight.baby_activity[i];
                        glColor4f(0.6f, 1.0f, 0.8f, 0.85f);
                        snprintf(buf, sizeof(buf), "  Baby %d (Family %d): %d to basket, %d eaten", 
                                 activity->baby_id, activity->family_id, activity->to_basket, activity->eaten);
                        draw_text(hud_x, activity_y, buf);
                        activity_y -= 0.32f;
                    }
                }
            }
        } else if (g_sim->active_fight.active && t > g_sim->active_fight.until_ms && !g_sim->active_fight.printed) {
            // Fight just ended - print final stats to terminal for logging
            g_sim->active_fight.printed = true;
            printf("⚔ %s FIGHT: Family %d WINS vs Family %d\n", g_sim->active_fight.type, 
                   g_sim->active_fight.winner_id, g_sim->active_fight.loser_id);
            printf("  Bananas stolen: %d\n", g_sim->active_fight.bananas_stolen);
            printf("  Family %d: Energy %d -> %d (-%d)\n", g_sim->active_fight.winner_id,
                   g_sim->active_fight.winner_energy_before, g_sim->active_fight.winner_energy_after,
                   g_sim->active_fight.winner_energy_before - g_sim->active_fight.winner_energy_after);
            printf("  Family %d: Energy %d -> %d (-%d)\n", g_sim->active_fight.loser_id,
                   g_sim->active_fight.loser_energy_before, g_sim->active_fight.loser_energy_after,
                   g_sim->active_fight.loser_energy_before - g_sim->active_fight.loser_energy_after);
            
            // Print baby activity summary to terminal
            if (g_sim->active_fight.is_male_fight && g_sim->active_fight.baby_activity_count > 0) {
                printf("  Baby Activity Summary:\n");
                for (int i = 0; i < g_sim->active_fight.baby_activity_count; i++) {
                    BabyActivityDuringFight *activity = &g_sim->active_fight.baby_activity[i];
                    printf("    Baby %d (Family %d): %d to basket, %d eaten\n",  
                           activity->baby_id, activity->family_id, activity->to_basket, activity->eaten);
                }
            }
            
            if (g_sim->active_fight.is_male_fight) {
                printf("  Total eaten by babies: %d\n", g_sim->active_fight.eaten_during_fight);
            }
            g_sim->active_fight.active = false;
        }
    }

    // Display simulation stopped message if simulation has ended
    if (!g_sim->running) {
        glColor4f(1.0f, 0.2f, 0.2f, 0.95f);
        char buf[512];
        snprintf(buf, sizeof(buf), "=== SIMULATION STOPPED ===");
        draw_text_huge(2.0f, 3.0f, buf);
        glColor4f(1.0f, 0.6f, 0.6f, 0.95f);
        snprintf(buf, sizeof(buf), "Reason: %.240s", g_sim->stop_reason);
        draw_text_big(2.0f, 1.8f, buf);
    }

    pthread_mutex_unlock(&g_sim->mu);

    glutSwapBuffers();
}

//
// render_gl_timer - Timer callback for animation refresh
// 
// Purpose: Called by GLUT at regular intervals to refresh the display.
//          This maintains the animation loop at approximately 60 FPS.
// 
// Behavior:
//  - Posts a display redraw request to trigger render_gl_display
//  - Schedules itself to run again after ~16ms (1000ms / 60 fps)
//  - Checks if simulation should stop, and cleanly exits if needed
// 
// Parameters:
//   value: Timer ID (unused in this implementation)
//
void render_gl_timer(int value) {
    (void)value;
    if (!g_sim) return;

    // Lock mutex and check if simulation is still running
    pthread_mutex_lock(&g_sim->mu);
    int should_quit = !g_sim->running;  // Snapshot whether simulation should continue
    pthread_mutex_unlock(&g_sim->mu);

    // Request a redraw for the next frame
    glutPostRedisplay();
    // Schedule this timer to run again in ~16ms (approximately 60 FPS animation frame rate)
    glutTimerFunc(16, render_gl_timer, 0);

    // If simulation has stopped, perform cleanup and exit the program
    if (should_quit) {
        // GLUT doesn't have a portable way to exit the main loop cleanly
        // Clean up simulation threads before exiting to prevent resource leaks
        sim_join_and_destroy(g_sim);
        exit(0);
    }
}

//
// render_gl_keyboard - Handle regular character key presses
// 
// Purpose: Processes user input from the keyboard to control the visualization
//          and interact with the simulation.
// 
// Supported keys:
//  - ESC, 'q', 'Q':  Quit the simulation gracefully
//  - 'g', 'G':       Toggle grid display on/off (shows cell boundaries)
//  - 'h', 'H':       Toggle HUD display on/off (show/hide statistics panel)
//  - 'r', 'R':       Reset zoom and pan to defaults (show entire maze)
//  - '+', '=':       Zoom in to see details
//  - '-', '_':       Zoom out to see more of the maze
// 
// Parameters:
//   key: The ASCII code of the pressed key
//   x, y: Mouse coordinates (unused in this implementation)
//
void render_gl_keyboard(unsigned char key, int x, int y) {
    (void)x;
    (void)y;
    if (!g_sim) return;

    switch (key) {
        case 27: // ESC key code
        case 'q':
        case 'Q':
            // Request graceful shutdown of the simulation thread
            sim_request_stop(g_sim, "User quit");
            break;
        case 'g':
        case 'G':
            // Toggle the debug grid display on/off (shows cell boundaries)
            g_show_grid = !g_show_grid;
            break;
        case 'h':
        case 'H':
            // Toggle HUD visibility and recalculate camera boundaries
            g_show_hud = !g_show_hud;
            clamp_camera();
            break;
        case 'r':
        case 'R':
            // Reset camera to default zoom and pan position (show entire maze)
            g_zoom = 1.0f;
            g_pan_x = 0.0f;
            g_pan_y = 0.0f;
            clamp_camera();
            break;
        case '+':
        case '=':
            // Zoom in - multiply zoom by 1.08 (8% magnification per keystroke)
            g_zoom *= 1.08f;
            clamp_camera();
            break;
        case '-':
        case '_':
            // Zoom out - divide zoom by 1.08 (8% magnification reduction)
            g_zoom /= 1.08f;
            clamp_camera();
            break;
        default:
            break;
    }
}

//
// render_gl_special - Handle special (non-character) key presses
// 
// Purpose: Processes arrow keys and other special keys for navigating
//          the camera around the maze.
// 
// Supported keys:
//  - Left Arrow:  Pan camera left (move view to the left)
//  - Right Arrow: Pan camera right (move view to the right)
//  - Up Arrow:    Pan camera up (move view upward)
//  - Down Arrow:  Pan camera down (move view downward)
// 
// Feature: The step size for panning is scaled inversely by zoom level,
//         meaning zoomed-in views pan smaller distances per keystroke,
//         while zoomed-out views pan larger distances for consistent feel.
// 
// Parameters:
//   key: Special key code from GLUT (e.g., GLUT_KEY_LEFT)
//   x, y: Mouse coordinates (unused)
//
void render_gl_special(int key, int x, int y) {
    (void)x;
    (void)y;
    if (!g_sim) return;

    // Calculate step distance for camera panning (scales inversely with zoom)
    // Zoomed-in views pan smaller distances per keystroke, zoomed-out views pan larger
    float step = 0.7f / g_zoom;
    switch (key) {
        case GLUT_KEY_LEFT:
            // Move camera left (decrease pan_x to shift view left)
            g_pan_x -= step;
            break;
        case GLUT_KEY_RIGHT:
            // Move camera right (increase pan_x to shift view right)
            g_pan_x += step;
            break;
        case GLUT_KEY_UP:
            // Move camera up (increase pan_y to shift view upward)
            g_pan_y += step;
            break;
        case GLUT_KEY_DOWN:
            // Move camera down (decrease pan_y to shift view downward)
            g_pan_y -= step;
            break;
        default:
            break;
    }
    // Enforce camera boundary constraints after any pan movement
    clamp_camera();
}
