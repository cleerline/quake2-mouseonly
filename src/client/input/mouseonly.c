/*
 * Mouse-Only Control System for Yamagi Quake II
 *
 * Implements three selectable 3-button + scroll wheel control presets,
 * RMB + Scroll chord actions, full mouse-only menu navigation, and
 * lightweight 2D HUD indicators & radial wheel.
 */

#include <math.h>
#include <string.h>

#include "../header/client.h"
#include "../header/keyboard.h"
#include "../header/screen.h"
#include "header/input.h"
#include "header/mouseonly.h"

/* External input cvars defined in sdl2.c / sdl3.c and cl_input.c */
extern cvar_t *m_pitch;
extern cvar_t *m_yaw;
extern cvar_t *cl_forwardspeed;
extern cvar_t *cl_sidespeed;
extern cvar_t *cl_upspeed;
extern cvar_t *cl_run;
extern int abort_cinematic;

/* Mouse-Only cvars */
cvar_t *mo_enable;
cvar_t *mo_preset;
cvar_t *mo_rmb_scroll;
cvar_t *mo_strafe_yaxis;
cvar_t *mo_strafe_sens;
cvar_t *mo_doubleclick_ms;
cvar_t *mo_hud;

/* Radial wheel wedge indices (Preset 3) */
typedef enum
{
	RADIAL_NONE = -1,
	RADIAL_AUTOWALK = 0,  /* Top (N) */
	RADIAL_USE_ITEM = 1,  /* Top-Right (NE) */
	RADIAL_NEXT_ITEM = 2, /* Bottom-Right (SE) */
	RADIAL_CROUCH = 3,    /* Bottom (S) */
	RADIAL_QUICKSAVE = 4, /* Bottom-Left (SW) */
	RADIAL_PAUSE = 5,     /* Top-Left (NW) */
	RADIAL_COUNT = 6
} mo_radial_item_t;

static const char *radial_labels[RADIAL_COUNT] = {
	"AUTO-WALK",
	"USE ITEM",
	"NEXT ITEM",
	"CROUCH",
	"QUICKSAVE",
	"MENU"
};

/* Runtime state */
static keydest_t last_key_dest = key_game;
static int last_preset = -1;

static qboolean lmb_down = false;
static qboolean lmb_fire_impulse = false;
static qboolean rmb_down = false;
static qboolean rmb_scrolled = false;
static qboolean mmb_down = false;

static qboolean menu_rmb_down = false;
static qboolean menu_rmb_scrolled = false;

static unsigned int mmb_down_time = 0;
static unsigned int last_mmb_click_time = 0;
static float mmb_move_accum = 0.0f;
static qboolean mmb_suppress_release = false;

static unsigned int jump_until_ms = 0;
static unsigned int backpedal_until_ms = 0;
static qboolean crouch_toggled = false;
static qboolean strafe_toggled = false;
static qboolean autofire_toggled = false;

static unsigned int rmb_down_time = 0;
static unsigned int last_rmb_tap_time = 0;
static qboolean rmb_had_lmb = false;

/* Gear / Throttle values: -2 (fast back), -1 (back), 0 (stop), +1 (walk), +2 (run) */
static int rmb_gear = 2;
static int throttle_gear = 0;
static int autowalk_gear = 0;

/* Smoothed velocity-based strafe/forward movement (counts/sec -> QU/s) */
static float strafe_vel_x = 0.0f;
static float strafe_vel_y = 0.0f;

/* Radial menu state (Preset 3) */
static qboolean radial_open = false;
static float radial_x = 0.0f;
static float radial_y = 0.0f;
static int radial_selected = RADIAL_NONE;

/* Brief HUD toast message */
static char mo_toast_text[48] = {0};
static unsigned int mo_toast_until_ms = 0;

/* ------------------------------------------------------------------ */

static void
MO_ShowToast(const char *text, unsigned int duration_ms)
{
	if (!text)
	{
		return;
	}

	Q_strlcpy(mo_toast_text, text, sizeof(mo_toast_text));
	mo_toast_until_ms = (unsigned int)Sys_Milliseconds() + duration_ms;
}

static void
MO_SendVirtualKey(int key)
{
	Key_Event(key, true, true);
	Key_Event(key, false, true);
}

static int
MO_GetPreset(void)
{
	int p = (int)mo_preset->value;

	if (p < MO_PRESET_HOLD_WALK || p > MO_PRESET_TWIN_STRAFE)
	{
		p = MO_PRESET_HOLD_WALK;
	}

	return p;
}

static int
MO_GetEffectiveRmbScroll(int preset)
{
	int mode = (int)mo_rmb_scroll->value;

	if (mode == MO_RMBSCROLL_PRESET_DEFAULT)
	{
		if (preset == MO_PRESET_STRAFE_THROTTLE)
		{
			return MO_RMBSCROLL_WEAPONS;
		}

		return MO_RMBSCROLL_JUMP_CROUCH;
	}

	if (mode < MO_RMBSCROLL_JUMP_CROUCH || mode > MO_RMBSCROLL_GEAR)
	{
		return MO_RMBSCROLL_JUMP_CROUCH;
	}

	return mode;
}

static int
MO_GetDefaultForwardGear(void)
{
	return (cl_run && cl_run->value) ? 2 : 1;
}

static float
MO_GearToForwardSpeed(int gear)
{
	float base = (cl_forwardspeed) ? cl_forwardspeed->value : 200.0f;

	switch (gear)
	{
		case -2: return -base * 2.0f;
		case -1: return -base;
		case  0: return 0.0f;
		case  1: return base;
		case  2: return base * 2.0f;
		default: return 0.0f;
	}
}

static const char *
MO_GearLabel(int gear)
{
	switch (gear)
	{
		case -2: return "BACK++";
		case -1: return "BACK";
		case  0: return "STOP";
		case  1: return "WALK";
		case  2: return "RUN";
		default: return "STOP";
	}
}

static void
MO_TriggerJump(void)
{
	unsigned int now = (unsigned int)Sys_Milliseconds();

	crouch_toggled = false;
	jump_until_ms = now + 140;
}

static void
MO_ToggleCrouch(void)
{
	crouch_toggled = !crouch_toggled;
	MO_ShowToast(crouch_toggled ? "CROUCH ON" : "CROUCH OFF", 900);
}

static void
MO_UpdateRadialSelection(void)
{
	float dist = sqrtf(radial_x * radial_x + radial_y * radial_y);

	if (dist < 18.0f)
	{
		radial_selected = RADIAL_NONE;
		return;
	}

	/* Angle in degrees, 0 = up (North), increasing clockwise */
	float angle = atan2f(radial_x, -radial_y) * (180.0f / (float)M_PI);

	if (angle < 0.0f)
	{
		angle += 360.0f;
	}

	/* 6 wedges of 60 deg each, centered at 0, 60, 120, 180, 240, 300 */
	int idx = ((int)((angle + 30.0f) / 60.0f)) % RADIAL_COUNT;
	radial_selected = idx;
}

static void
MO_ExecuteRadialItem(int item)
{
	switch (item)
	{
		case RADIAL_AUTOWALK:
			if (autowalk_gear != 0)
			{
				autowalk_gear = 0;
				MO_ShowToast("AUTO-WALK OFF", 1000);
			}
			else
			{
				autowalk_gear = MO_GetDefaultForwardGear();
				MO_ShowToast("AUTO-WALK ON", 1000);
			}
			break;

		case RADIAL_USE_ITEM:
			Cbuf_AddText("invuse\n");
			MO_ShowToast("USE ITEM", 800);
			break;

		case RADIAL_NEXT_ITEM:
			Cbuf_AddText("invnext\n");
			MO_ShowToast("NEXT ITEM", 800);
			break;

		case RADIAL_CROUCH:
			MO_ToggleCrouch();
			break;

		case RADIAL_QUICKSAVE:
			Cbuf_AddText("save quick\n");
			MO_ShowToast("QUICKSAVE", 1200);
			break;

		case RADIAL_PAUSE:
			MO_SendVirtualKey(K_ESCAPE);
			break;

		default:
			break;
	}
}

static void
MO_CheckContextChanges(void)
{
	int preset = MO_GetPreset();

	if (cls.key_dest != last_key_dest)
	{
		last_key_dest = cls.key_dest;

		lmb_down = false;
		lmb_fire_impulse = false;
		rmb_down = false;
		rmb_scrolled = false;
		rmb_had_lmb = false;
		mmb_down = false;
		mmb_suppress_release = false;
		menu_rmb_down = false;
		menu_rmb_scrolled = false;
		radial_open = false;
		radial_selected = RADIAL_NONE;
		strafe_vel_x = 0.0f;
		strafe_vel_y = 0.0f;
		backpedal_until_ms = 0;

		if (cls.key_dest != key_game)
		{
			/* Safety: stop cruise/auto-walk/auto-fire when entering menus */
			throttle_gear = 0;
			autowalk_gear = 0;
			autofire_toggled = false;
		}
	}

	if (preset != last_preset)
	{
		last_preset = preset;
		strafe_toggled = false;
		autofire_toggled = false;
		backpedal_until_ms = 0;
		throttle_gear = 0;
		autowalk_gear = 0;
		rmb_gear = MO_GetDefaultForwardGear();
		radial_open = false;
		radial_selected = RADIAL_NONE;
		strafe_vel_x = 0.0f;
		strafe_vel_y = 0.0f;
	}
}

/* ------------------------------------------------------------------ */

void
MO_Init(void)
{
	mo_enable = Cvar_Get("mo_enable", "1", CVAR_ARCHIVE);
	mo_preset = Cvar_Get("mo_preset", "0", CVAR_ARCHIVE);
	mo_rmb_scroll = Cvar_Get("mo_rmb_scroll", "0", CVAR_ARCHIVE);
	mo_strafe_yaxis = Cvar_Get("mo_strafe_yaxis", "0", CVAR_ARCHIVE);
	mo_strafe_sens = Cvar_Get("mo_strafe_sens", "1.5", CVAR_ARCHIVE);
	mo_doubleclick_ms = Cvar_Get("mo_doubleclick_ms", "320", CVAR_ARCHIVE);
	mo_hud = Cvar_Get("mo_hud", "1", CVAR_ARCHIVE);

	MO_ResetState();
}

void
MO_ResetState(void)
{
	lmb_down = false;
	lmb_fire_impulse = false;
	rmb_down = false;
	rmb_scrolled = false;
	mmb_down = false;
	mmb_suppress_release = false;
	menu_rmb_down = false;
	menu_rmb_scrolled = false;
	mmb_down_time = 0;
	last_mmb_click_time = 0;
	mmb_move_accum = 0.0f;
	jump_until_ms = 0;
	backpedal_until_ms = 0;
	crouch_toggled = false;
	strafe_toggled = false;
	autofire_toggled = false;
	rmb_down_time = 0;
	last_rmb_tap_time = 0;
	rmb_had_lmb = false;
	rmb_gear = MO_GetDefaultForwardGear();
	throttle_gear = 0;
	autowalk_gear = 0;
	strafe_vel_x = 0.0f;
	strafe_vel_y = 0.0f;
	radial_open = false;
	radial_x = 0.0f;
	radial_y = 0.0f;
	radial_selected = RADIAL_NONE;
	mo_toast_text[0] = '\0';
	mo_toast_until_ms = 0;
}

qboolean
MO_IsEnabled(void)
{
	return (mo_enable && mo_enable->value != 0.0f);
}

/* ------------------------------------------------------------------ */

qboolean
MO_HandleMouseButton(int button, qboolean down)
{
	unsigned int now;
	int preset;

	if (!MO_IsEnabled())
	{
		return false;
	}

	/* Only intercept the standard 3 buttons */
	if (button != MO_BTN_LEFT && button != MO_BTN_MIDDLE && button != MO_BTN_RIGHT)
	{
		return false;
	}

	MO_CheckContextChanges();
	now = (unsigned int)Sys_Milliseconds();

	/* Attract loop (title demo): any click opens Main Menu */
	if (cl.attractloop && cls.key_dest != key_menu)
	{
		if (down)
		{
			MO_SendVirtualKey(K_ESCAPE);
		}
		return true;
	}

	/* Console: allow RMB tap or double MMB to escape back to menu without keyboard */
	if (cls.key_dest == key_console)
	{
		if (button == MO_BTN_RIGHT && !down)
		{
			MO_SendVirtualKey(K_ESCAPE);
		}
		else if (button == MO_BTN_MIDDLE && down)
		{
			unsigned int dc_ms = (unsigned int)Q_clamp(mo_doubleclick_ms->value, 150.0f, 600.0f);

			if (last_mmb_click_time && (now - last_mmb_click_time) <= dc_ms)
			{
				last_mmb_click_time = 0;
				MO_SendVirtualKey(K_ESCAPE);
			}
			else
			{
				last_mmb_click_time = now;
			}
		}
		return true;
	}

	/* Menu navigation: 100% mouse-only */
	if (cls.key_dest == key_menu)
	{
		if (button == MO_BTN_LEFT)
		{
			if (down)
			{
				MO_SendVirtualKey(K_ENTER);
			}
			return true;
		}
		else if (button == MO_BTN_RIGHT)
		{
			if (down)
			{
				menu_rmb_down = true;
				menu_rmb_scrolled = false;
			}
			else
			{
				if (menu_rmb_down && !menu_rmb_scrolled)
				{
					MO_SendVirtualKey(K_ESCAPE);
				}
				menu_rmb_down = false;
				menu_rmb_scrolled = false;
			}
			return true;
		}
		else if (button == MO_BTN_MIDDLE)
		{
			if (down)
			{
				unsigned int dc_ms = (unsigned int)Q_clamp(mo_doubleclick_ms->value, 150.0f, 600.0f);

				if (last_mmb_click_time && (now - last_mmb_click_time) <= dc_ms)
				{
					last_mmb_click_time = 0;
					MO_SendVirtualKey(K_ESCAPE);
				}
				else
				{
					last_mmb_click_time = now;
				}
			}
			return true;
		}
	}

	/* Disconnected / non-game states (e.g. loading/chat) */
	if (cls.key_dest != key_game)
	{
		return false;
	}

	/* Cinematics: LMB or RMB skips cutscene */
	if (cl.cinematictime > 0)
	{
		if (down && (button == MO_BTN_LEFT || button == MO_BTN_RIGHT))
		{
			abort_cinematic = cls.realtime;
		}
		else if (down && button == MO_BTN_MIDDLE)
		{
			MO_SendVirtualKey(K_ESCAPE);
		}
		return true;
	}

	/* Paused in-game (outside menu): double MMB (or double RMB in twin-strafe) opens menu */
	if ((int)cl_paused->value != 0)
	{
		if (button == MO_BTN_MIDDLE && down)
		{
			unsigned int dc_ms = (unsigned int)Q_clamp(mo_doubleclick_ms->value, 150.0f, 600.0f);

			if (last_mmb_click_time && (now - last_mmb_click_time) <= dc_ms)
			{
				last_mmb_click_time = 0;
				MO_SendVirtualKey(K_ESCAPE);
			}
			else
			{
				last_mmb_click_time = now;
			}
		}
		else if (button == MO_BTN_RIGHT && down && MO_GetPreset() == MO_PRESET_TWIN_STRAFE)
		{
			unsigned int dc_ms = (unsigned int)Q_clamp(mo_doubleclick_ms->value, 150.0f, 600.0f);

			if (last_rmb_tap_time && (now - last_rmb_tap_time) <= dc_ms)
			{
				last_rmb_tap_time = 0;
				MO_SendVirtualKey(K_ESCAPE);
			}
			else
			{
				last_rmb_tap_time = now;
			}
		}
		return true;
	}

	preset = MO_GetPreset();

	/* Left Mouse Button */
	if (button == MO_BTN_LEFT)
	{
		if (preset == MO_PRESET_TWIN_STRAFE)
		{
			lmb_down = down;
			if (down && rmb_down)
			{
				/* Pressing both cancels any backpedal pulse and suppresses RMB double-tap */
				backpedal_until_ms = 0;
				rmb_had_lmb = true;
			}
			return true;
		}

		if (radial_open && down)
		{
			int sel = radial_selected;
			radial_open = false;
			radial_selected = RADIAL_NONE;
			mmb_suppress_release = true;
			MO_ExecuteRadialItem(sel);
			return true;
		}

		lmb_down = down;
		if (down)
		{
			lmb_fire_impulse = true;
			cls.forcePacket = true;
		}
		return true;
	}

	/* Right Mouse Button */
	if (button == MO_BTN_RIGHT)
	{
		if (down)
		{
			rmb_down = true;
			rmb_scrolled = false;
			rmb_down_time = now;
			rmb_had_lmb = lmb_down;

			if (preset == MO_PRESET_HOLD_WALK)
			{
				rmb_gear = MO_GetDefaultForwardGear();
			}
			else if (preset == MO_PRESET_TWIN_STRAFE)
			{
				if (lmb_down)
				{
					backpedal_until_ms = 0;
				}
			}
		}
		else
		{
			if (preset == MO_PRESET_TOGGLE_RADIAL && rmb_down && !rmb_scrolled)
			{
				strafe_toggled = !strafe_toggled;
				strafe_vel_x = 0.0f;
				strafe_vel_y = 0.0f;
				MO_ShowToast(strafe_toggled ? "STRAFE MODE" : "AIM MODE", 900);
			}
			else if (preset == MO_PRESET_TWIN_STRAFE && rmb_down && !rmb_scrolled && !rmb_had_lmb)
			{
				unsigned int held_ms = now - rmb_down_time;
				unsigned int dc_ms = (unsigned int)Q_clamp(mo_doubleclick_ms->value, 150.0f, 600.0f);

				/* Quick double-tap RMB opens Pause Menu without conflicting with MMB fire toggle */
				if (held_ms < 200)
				{
					if (last_rmb_tap_time && (now - last_rmb_tap_time) <= dc_ms)
					{
						last_rmb_tap_time = 0;
						rmb_down = false;
						rmb_scrolled = false;
						autofire_toggled = false;
						backpedal_until_ms = 0;
						MO_SendVirtualKey(K_ESCAPE);
						return true;
					}
					last_rmb_tap_time = now;
				}
				else
				{
					last_rmb_tap_time = 0;
				}
			}

			rmb_down = false;
			rmb_scrolled = false;
			rmb_had_lmb = false;

			if (preset == MO_PRESET_HOLD_WALK)
			{
				rmb_gear = MO_GetDefaultForwardGear();
			}
		}
		return true;
	}

	/* Middle Mouse Button */
	if (button == MO_BTN_MIDDLE)
	{
		unsigned int dc_ms = (unsigned int)Q_clamp(mo_doubleclick_ms->value, 150.0f, 600.0f);

		if (preset == MO_PRESET_TWIN_STRAFE)
		{
			mmb_down = down;
			if (down)
			{
				autofire_toggled = !autofire_toggled;
				if (autofire_toggled)
				{
					lmb_fire_impulse = true;
					cls.forcePacket = true;
					MO_ShowToast("FIRE ON", 700);
				}
				else
				{
					MO_ShowToast("FIRE OFF", 700);
				}
			}
			return true;
		}

		if (down)
		{
			/* Double-click opens Pause / Main Menu (Esc) in all presets */
			if (last_mmb_click_time && (now - last_mmb_click_time) <= dc_ms)
			{
				last_mmb_click_time = 0;
				mmb_down = false;
				mmb_suppress_release = true;
				radial_open = false;
				radial_selected = RADIAL_NONE;
				throttle_gear = 0;
				autowalk_gear = 0;
				MO_SendVirtualKey(K_ESCAPE);
				return true;
			}

			last_mmb_click_time = now;
			mmb_down = true;
			mmb_down_time = now;
			mmb_move_accum = 0.0f;
			mmb_suppress_release = false;
			radial_x = 0.0f;
			radial_y = 0.0f;
			radial_selected = RADIAL_NONE;
		}
		else
		{
			unsigned int held_ms = now - mmb_down_time;
			qboolean was_down = mmb_down;
			qboolean was_radial = radial_open;
			int sel = radial_selected;

			mmb_down = false;
			radial_open = false;
			radial_selected = RADIAL_NONE;

			if (!was_down || mmb_suppress_release)
			{
				mmb_suppress_release = false;
				return true;
			}

			if (preset == MO_PRESET_HOLD_WALK)
			{
				/* Short tap without dragging = Jump; hold/drag was Strafe Mode */
				if (held_ms < 220 && mmb_move_accum < 22.0f)
				{
					MO_TriggerJump();
				}
			}
			else if (preset == MO_PRESET_STRAFE_THROTTLE)
			{
				/* Short tap = Jump; hold >= 200ms was Hold-Crouch */
				if (held_ms < 220)
				{
					MO_TriggerJump();
				}
			}
			else if (preset == MO_PRESET_TOGGLE_RADIAL)
			{
				if (was_radial)
				{
					MO_ExecuteRadialItem(sel);
				}
				else if (held_ms < 200)
				{
					MO_TriggerJump();
				}
			}
		}
		return true;
	}

	return false;
}

/* ------------------------------------------------------------------ */

static void
MO_HandleRmbScrollChord(int dir, int preset)
{
	int action = MO_GetEffectiveRmbScroll(preset);

	switch (action)
	{
		case MO_RMBSCROLL_JUMP_CROUCH:
			if (dir > 0)
			{
				MO_TriggerJump();
			}
			else
			{
				MO_ToggleCrouch();
			}
			break;

		case MO_RMBSCROLL_WEAPONS:
			Cbuf_AddText(dir > 0 ? "weapnext\n" : "weapprev\n");
			break;

		case MO_RMBSCROLL_GEAR:
			if (preset == MO_PRESET_HOLD_WALK)
			{
				rmb_gear = (int)Q_clamp((float)(rmb_gear + dir), -2.0f, 2.0f);
				MO_ShowToast(va("GEAR: %s", MO_GearLabel(rmb_gear)), 900);
			}
			else if (preset == MO_PRESET_STRAFE_THROTTLE)
			{
				throttle_gear = (int)Q_clamp((float)(throttle_gear + dir), -2.0f, 2.0f);
				MO_ShowToast(va("THROTTLE: %s", MO_GearLabel(throttle_gear)), 900);
			}
			else
			{
				autowalk_gear = (int)Q_clamp((float)(autowalk_gear + dir), -2.0f, 2.0f);
				MO_ShowToast(va("AUTO: %s", MO_GearLabel(autowalk_gear)), 900);
			}
			break;

		default:
			break;
	}
}

qboolean
MO_HandleMouseWheel(int wheel_y)
{
	int dir;
	int preset;

	if (!MO_IsEnabled() || wheel_y == 0)
	{
		return false;
	}

	MO_CheckContextChanges();
	dir = (wheel_y > 0) ? 1 : -1;

	/* Let console scroll normally */
	if (cls.key_dest == key_console)
	{
		return false;
	}

	/* Menu navigation: Scroll = Up/Down, RMB+Scroll = Right/Left (sliders & options) */
	if (cls.key_dest == key_menu)
	{
		if (menu_rmb_down)
		{
			menu_rmb_scrolled = true;
			MO_SendVirtualKey(dir > 0 ? K_RIGHTARROW : K_LEFTARROW);
		}
		else
		{
			MO_SendVirtualKey(dir > 0 ? K_UPARROW : K_DOWNARROW);
		}
		return true;
	}

	if (cls.key_dest != key_game || (int)cl_paused->value != 0)
	{
		return false;
	}

	preset = MO_GetPreset();

	/* RMB + Scroll chord! */
	if (rmb_down)
	{
		rmb_scrolled = true;
		MO_HandleRmbScrollChord(dir, preset);
		return true;
	}

	/* Scroll wheel alone */
	if (preset == MO_PRESET_STRAFE_THROTTLE)
	{
		throttle_gear = (int)Q_clamp((float)(throttle_gear + dir), -2.0f, 2.0f);
		MO_ShowToast(va("THROTTLE: %s", MO_GearLabel(throttle_gear)), 800);
	}
	else if (preset == MO_PRESET_TWIN_STRAFE)
	{
		unsigned int now = (unsigned int)Sys_Milliseconds();

		if (dir < 0)
		{
			/* Scroll Down: smooth backpedal pulse (continuous when rolling) */
			backpedal_until_ms = now + 260;
		}
		else
		{
			/* Scroll Up: stop backpedal if active, otherwise cycle to next weapon */
			if (now < backpedal_until_ms)
			{
				backpedal_until_ms = 0;
			}
			else
			{
				Cbuf_AddText("weapnext\n");
			}
		}
	}
	else
	{
		Cbuf_AddText(dir > 0 ? "weapnext\n" : "weapprev\n");
	}

	return true;
}

/* ------------------------------------------------------------------ */

static qboolean
MO_IsStrafeActive(int preset)
{
	if (preset == MO_PRESET_HOLD_WALK)
	{
		return mmb_down;
	}
	else if (preset == MO_PRESET_STRAFE_THROTTLE)
	{
		return rmb_down;
	}
	else if (preset == MO_PRESET_TOGGLE_RADIAL)
	{
		return strafe_toggled && !radial_open;
	}

	return false;
}

void
MO_ApplyMove(usercmd_t *cmd, float raw_dx, float raw_dy, float scaled_dx, float scaled_dy)
{
	unsigned int now;
	int preset;
	qboolean strafe_active;
	qboolean hold_crouch = false;
	float dt;
	float max_side;
	float max_fwd;

	if (!MO_IsEnabled())
	{
		return;
	}

	MO_CheckContextChanges();

	if (cls.key_dest != key_game || (int)cl_paused->value != 0)
	{
		return;
	}

	now = (unsigned int)Sys_Milliseconds();
	preset = MO_GetPreset();
	dt = Q_clamp(cls.rframetime, 0.001f, 0.05f);
	max_side = (cl_sidespeed ? cl_sidespeed->value : 200.0f) * 2.0f;
	max_fwd = (cl_forwardspeed ? cl_forwardspeed->value : 200.0f) * 2.0f;

	/* Track MMB drag distance & hold transitions */
	if (mmb_down)
	{
		mmb_move_accum += fabsf(raw_dx) + fabsf(raw_dy);

		if (preset == MO_PRESET_TOGGLE_RADIAL)
		{
			if (!radial_open && (now - mmb_down_time) >= 180)
			{
				radial_open = true;
				radial_x = 0.0f;
				radial_y = 0.0f;
				radial_selected = RADIAL_NONE;
			}
		}
		else if (preset == MO_PRESET_STRAFE_THROTTLE)
		{
			if ((now - mmb_down_time) >= 200)
			{
				hold_crouch = true;
			}
		}
	}

	/* Preset 3 Radial Wheel captures mouse movement while open */
	if (radial_open)
	{
		float len;
		const float max_radius = 75.0f;

		radial_x += raw_dx * 0.65f;
		radial_y += raw_dy * 0.65f;
		len = sqrtf(radial_x * radial_x + radial_y * radial_y);

		if (len > max_radius)
		{
			radial_x = (radial_x / len) * max_radius;
			radial_y = (radial_y / len) * max_radius;
		}

		MO_UpdateRadialSelection();
		return;
	}

	strafe_active = MO_IsStrafeActive(preset);

	/* Mouse X/Y: Aiming vs Strafe Mode */
	if (strafe_active)
	{
		float sens = Q_clamp(mo_strafe_sens->value, 0.5f, 5.0f);
		float alpha = 1.0f - expf(-dt / 0.035f);
		float target_vx = (raw_dx / dt) * sens * 0.55f;
		float target_vy = -(raw_dy / dt) * sens * 0.55f;

		strafe_vel_x += (target_vx - strafe_vel_x) * alpha;
		if (fabsf(strafe_vel_x) < 10.0f && raw_dx == 0.0f)
		{
			strafe_vel_x = 0.0f;
		}
		strafe_vel_x = Q_clamp(strafe_vel_x, -max_side, max_side);
		cmd->sidemove += strafe_vel_x;

		if ((int)mo_strafe_yaxis->value == MO_STRAFE_Y_PITCH)
		{
			cl.viewangles[PITCH] += m_pitch->value * scaled_dy;
			strafe_vel_y = 0.0f;
		}
		else
		{
			strafe_vel_y += (target_vy - strafe_vel_y) * alpha;
			if (fabsf(strafe_vel_y) < 10.0f && raw_dy == 0.0f)
			{
				strafe_vel_y = 0.0f;
			}
			strafe_vel_y = Q_clamp(strafe_vel_y, -max_fwd, max_fwd);
			cmd->forwardmove += strafe_vel_y;
		}
	}
	else
	{
		strafe_vel_x = 0.0f;
		strafe_vel_y = 0.0f;

		if (scaled_dx || scaled_dy)
		{
			cl.viewangles[YAW] -= m_yaw->value * scaled_dx;
			cl.viewangles[PITCH] += m_pitch->value * scaled_dy;
		}
	}

	/* Continuous Forward / Reverse / Twin-Strafe movement per preset */
	if (preset == MO_PRESET_HOLD_WALK)
	{
		if (rmb_down)
		{
			cmd->forwardmove += MO_GearToForwardSpeed(rmb_gear);
		}
	}
	else if (preset == MO_PRESET_STRAFE_THROTTLE)
	{
		if (throttle_gear != 0)
		{
			cmd->forwardmove += MO_GearToForwardSpeed(throttle_gear);
		}
	}
	else if (preset == MO_PRESET_TOGGLE_RADIAL)
	{
		if (autowalk_gear != 0)
		{
			cmd->forwardmove += MO_GearToForwardSpeed(autowalk_gear);
		}
	}
	else if (preset == MO_PRESET_TWIN_STRAFE)
	{
		int def_gear = MO_GetDefaultForwardGear();
		float fwd_speed = MO_GearToForwardSpeed(def_gear);
		float side_speed = (cl_sidespeed ? cl_sidespeed->value : 200.0f) * (def_gear == 2 ? 2.0f : 1.0f);

		if (lmb_down && rmb_down)
		{
			/* Both buttons held: move forward */
			cmd->forwardmove += fwd_speed;
		}
		else if (lmb_down)
		{
			cmd->sidemove -= side_speed;
		}
		else if (rmb_down)
		{
			cmd->sidemove += side_speed;
		}

		/* Scroll Down backpedal pulse (unless moving forward with both buttons) */
		if (now < backpedal_until_ms && !(lmb_down && rmb_down))
		{
			cmd->forwardmove -= fwd_speed;
		}
		else if (autowalk_gear != 0 && !(lmb_down && rmb_down))
		{
			cmd->forwardmove += MO_GearToForwardSpeed(autowalk_gear);
		}
	}

	/* Clamp final movement speeds */
	cmd->forwardmove = Q_clamp(cmd->forwardmove, -max_fwd, max_fwd);
	cmd->sidemove = Q_clamp(cmd->sidemove, -max_side, max_side);

	/* Jump pulse / Crouch */
	if (now < jump_until_ms)
	{
		float up = (cl_upspeed ? cl_upspeed->value : 200.0f) * 2.0f;
		cmd->upmove += up;
	}
	else if (crouch_toggled || hold_crouch)
	{
		float down = (cl_upspeed ? cl_upspeed->value : 200.0f) * 2.0f;
		cmd->upmove -= down;
	}
}

void
MO_FinalizeCmd(usercmd_t *cmd)
{
	if (!MO_IsEnabled() || cls.key_dest != key_game)
	{
		return;
	}

	if (MO_GetPreset() == MO_PRESET_TWIN_STRAFE)
	{
		if (autofire_toggled || lmb_fire_impulse)
		{
			cmd->buttons |= BUTTON_ATTACK;
			lmb_fire_impulse = false;
		}
	}
	else if (lmb_down || lmb_fire_impulse)
	{
		cmd->buttons |= BUTTON_ATTACK;
		lmb_fire_impulse = false;
	}

	if (lmb_down || rmb_down || mmb_down || autofire_toggled)
	{
		cmd->buttons |= BUTTON_ANY;
	}
}

/* ------------------------------------------------------------------ */

static void
MO_DrawText(int x, int y, const char *s, float scale, qboolean alt)
{
	int cx = x;
	int step = (int)(8.0f * scale);

	while (*s)
	{
		int ch = (unsigned char)(*s);
		if (alt)
		{
			ch |= 0x80;
		}
		Draw_CharScaled(cx, y, ch, scale);
		cx += step;
		s++;
	}
}

static void
MO_DrawBox(int x, int y, int w, int h, int bg_color, int border_color)
{
	Draw_Fill(x, y, w, h, bg_color);
	Draw_Fill(x, y, w, 1, border_color);
	Draw_Fill(x, y + h - 1, w, 1, border_color);
	Draw_Fill(x, y, 1, h, border_color);
	Draw_Fill(x + w - 1, y, 1, h, border_color);
}

static void
MO_DrawRadialHUD(float scale)
{
	/* 6 wedge positions arranged in a ring around screen center */
	static const float dir_x[RADIAL_COUNT] = {  0.0f,  0.866f,  0.866f,  0.0f, -0.866f, -0.866f };
	static const float dir_y[RADIAL_COUNT] = { -1.0f, -0.5f,    0.5f,    1.0f,  0.5f,   -0.5f   };

	int cx = viddef.width / 2;
	int cy = viddef.height / 2;
	float ring_rx = 88.0f * scale;
	float ring_ry = 62.0f * scale;
	int pad_x = (int)(5.0f * scale);
	int pad_y = (int)(4.0f * scale);
	int char_w = (int)(8.0f * scale);
	int char_h = (int)(8.0f * scale);
	int i;

	for (i = 0; i < RADIAL_COUNT; i++)
	{
		const char *label = radial_labels[i];
		int len = (int)strlen(label);
		int bw = len * char_w + pad_x * 2;
		int bh = char_h + pad_y * 2;
		int bx = cx + (int)(dir_x[i] * ring_rx) - bw / 2;
		int by = cy + (int)(dir_y[i] * ring_ry) - bh / 2;
		qboolean sel = (i == radial_selected);

		MO_DrawBox(bx, by, bw, bh, sel ? 8 : 0, sel ? 209 : 4);
		MO_DrawText(bx + pad_x, by + pad_y, label, scale, sel);
	}

	/* Center cancel indicator + live radial cursor dot */
	{
		int dot_size = (int)(4.0f * scale);
		int dx = cx + (int)(radial_x * scale * 0.6f) - dot_size / 2;
		int dy = cy + (int)(radial_y * scale * 0.6f) - dot_size / 2;

		MO_DrawBox(cx - (int)(16.0f * scale), cy - (int)(7.0f * scale),
			(int)(32.0f * scale), (int)(14.0f * scale), 0, 4);
		MO_DrawText(cx - (int)(12.0f * scale), cy - (int)(4.0f * scale),
			"---", scale, radial_selected == RADIAL_NONE);

		Draw_Fill(dx, dy, dot_size, dot_size, 209);
	}
}

void
MO_DrawHUD(void)
{
	float scale;
	int preset;
	unsigned int now;
	char badge[64];
	qboolean strafe_active;
	qboolean highlight;

	if (!MO_IsEnabled() || !mo_hud || !mo_hud->value)
	{
		return;
	}

	if (cls.state != ca_active || cls.key_dest != key_game || cl.cinematictime > 0)
	{
		return;
	}

	scale = SCR_GetHUDScale();
	if (scale <= 0.0f)
	{
		return;
	}

	now = (unsigned int)Sys_Milliseconds();
	preset = MO_GetPreset();
	strafe_active = MO_IsStrafeActive(preset);

	/* Build concise status badge string */
	if (preset == MO_PRESET_TWIN_STRAFE)
	{
		if (lmb_down && rmb_down)
		{
			Q_strlcpy(badge, "FWD", sizeof(badge));
		}
		else if (lmb_down)
		{
			Q_strlcpy(badge, "STRAFE L", sizeof(badge));
		}
		else if (rmb_down)
		{
			Q_strlcpy(badge, "STRAFE R", sizeof(badge));
		}
		else if (now < backpedal_until_ms)
		{
			Q_strlcpy(badge, "BACK", sizeof(badge));
		}
		else
		{
			Q_strlcpy(badge, "AIM", sizeof(badge));
		}

		if (autofire_toggled)
		{
			Q_strlcat(badge, " [FIRE]", sizeof(badge));
		}
	}
	else if (strafe_active)
	{
		Q_strlcpy(badge, "STRAFE", sizeof(badge));
	}
	else if (preset == MO_PRESET_HOLD_WALK && rmb_down)
	{
		Com_sprintf(badge, sizeof(badge), "MOVE:%s", MO_GearLabel(rmb_gear));
	}
	else if (preset == MO_PRESET_STRAFE_THROTTLE)
	{
		Com_sprintf(badge, sizeof(badge), "THR:%s", MO_GearLabel(throttle_gear));
	}
	else if (preset == MO_PRESET_TOGGLE_RADIAL && autowalk_gear != 0)
	{
		Com_sprintf(badge, sizeof(badge), "AUTO:%s", MO_GearLabel(autowalk_gear));
	}
	else
	{
		Q_strlcpy(badge, "AIM", sizeof(badge));
	}

	if (crouch_toggled || (preset == MO_PRESET_STRAFE_THROTTLE && mmb_down && (now - mmb_down_time) >= 200))
	{
		Q_strlcat(badge, " [CROUCH]", sizeof(badge));
	}

	highlight = strafe_active || crouch_toggled || autofire_toggled ||
		(preset == MO_PRESET_STRAFE_THROTTLE && throttle_gear != 0) ||
		(preset == MO_PRESET_TOGGLE_RADIAL && autowalk_gear != 0);

	/* Draw compact top-center status pill */
	{
		int char_w = (int)(8.0f * scale);
		int char_h = (int)(8.0f * scale);
		int pad_x = (int)(5.0f * scale);
		int pad_y = (int)(3.0f * scale);
		int len = (int)strlen(badge);
		int bw = len * char_w + pad_x * 2;
		int bh = char_h + pad_y * 2;
		int bx = (viddef.width - bw) / 2;
		int by = (int)(6.0f * scale);

		MO_DrawBox(bx, by, bw, bh, 0, highlight ? 209 : 4);
		MO_DrawText(bx + pad_x, by + pad_y, badge, scale, highlight);

		/* Optional 5-step throttle bar directly below pill for Preset 2 or Gear mode */
		if (preset == MO_PRESET_STRAFE_THROTTLE ||
			(preset == MO_PRESET_HOLD_WALK && rmb_down && MO_GetEffectiveRmbScroll(preset) == MO_RMBSCROLL_GEAR))
		{
			int gear = (preset == MO_PRESET_STRAFE_THROTTLE) ? throttle_gear : rmb_gear;
			int seg_w = (int)(12.0f * scale);
			int seg_h = (int)(4.0f * scale);
			int gap = (int)(2.0f * scale);
			int total_w = 5 * seg_w + 4 * gap;
			int gx = (viddef.width - total_w) / 2;
			int gy = by + bh + (int)(2.0f * scale);
			int s;

			for (s = -2; s <= 2; s++)
			{
				int sx = gx + (s + 2) * (seg_w + gap);
				int col = 4;

				if (s == gear)
				{
					col = (s == 0) ? 15 : 209;
				}
				else if ((gear > 0 && s > 0 && s < gear) || (gear < 0 && s < 0 && s > gear))
				{
					col = 8;
				}

				Draw_Fill(sx, gy, seg_w, seg_h, col);
			}
		}

		/* Brief toast message underneath */
		if (mo_toast_text[0] && now < mo_toast_until_ms)
		{
			int tlen = (int)strlen(mo_toast_text);
			int tw = tlen * char_w;
			int tx = (viddef.width - tw) / 2;
			int ty = by + bh + (int)(10.0f * scale);

			MO_DrawText(tx, ty, mo_toast_text, scale, true);
		}
	}

	/* Draw Radial Wheel overlay when open in Preset 3 */
	if (radial_open)
	{
		MO_DrawRadialHUD(scale);
	}
}
