/*
 * Mouse-Only Control System for Yamagi Quake II
 *
 * Designed for standard 3-button + scroll wheel mice (e.g. Logitech M185),
 * providing full keyboard-free gameplay and menu navigation with selectable
 * control presets, RMB+Scroll chords, and a lightweight HUD/radial overlay.
 */

#ifndef MOUSEONLY_H
#define MOUSEONLY_H

#include "../../../common/header/shared.h"

typedef enum
{
	MO_PRESET_HOLD_WALK = 0,       /* Hold RMB to walk, hold MMB to strafe */
	MO_PRESET_STRAFE_THROTTLE = 1, /* Hold RMB to strafe, scroll = throttle */
	MO_PRESET_TOGGLE_RADIAL = 2,   /* Tap RMB toggles strafe, hold MMB = radial */
	MO_PRESET_TWIN_STRAFE = 3      /* LMB/RMB strafe L/R, both = fwd, MMB = fire toggle */
} mo_preset_t;

typedef enum
{
	MO_RMBSCROLL_PRESET_DEFAULT = 0, /* Jump/Crouch in P1/P3, Weapons in P2 */
	MO_RMBSCROLL_JUMP_CROUCH = 1,    /* Wheel Up = Jump, Wheel Down = Crouch toggle */
	MO_RMBSCROLL_WEAPONS = 2,        /* Wheel Up/Down = Next/Prev weapon */
	MO_RMBSCROLL_GEAR = 3            /* Wheel Up/Down = Run/Walk/Stop/Backpedal */
} mo_rmbscroll_t;

typedef enum
{
	MO_STRAFE_Y_MOVE = 0,  /* Mouse Y moves forward/back in strafe mode */
	MO_STRAFE_Y_PITCH = 1  /* Mouse Y keeps aiming pitch in strafe mode */
} mo_strafe_yaxis_t;

/* Button indices matching SDL_BUTTON_LEFT/MIDDLE/RIGHT */
#define MO_BTN_LEFT   1
#define MO_BTN_MIDDLE 2
#define MO_BTN_RIGHT  3

extern cvar_t *mo_enable;
extern cvar_t *mo_preset;
extern cvar_t *mo_rmb_scroll;
extern cvar_t *mo_strafe_yaxis;
extern cvar_t *mo_strafe_sens;
extern cvar_t *mo_doubleclick_ms;
extern cvar_t *mo_hud;

void MO_Init(void);
void MO_ResetState(void);
qboolean MO_IsEnabled(void);

/* Returns true if the mouse event was consumed by mouse-only mode */
qboolean MO_HandleMouseButton(int button, qboolean down);
qboolean MO_HandleMouseWheel(int wheel_y);

/* Applies mouse movement and mouse-only actions to viewangles and usercmd */
void MO_ApplyMove(usercmd_t *cmd, float raw_dx, float raw_dy, float scaled_dx, float scaled_dy);

/* Applies BUTTON_ATTACK / BUTTON_ANY during CL_FinalizeCmd */
void MO_FinalizeCmd(usercmd_t *cmd);

/* Draws the mouse-only HUD mode badge, throttle bar, and radial menu */
void MO_DrawHUD(void);

#endif /* MOUSEONLY_H */
