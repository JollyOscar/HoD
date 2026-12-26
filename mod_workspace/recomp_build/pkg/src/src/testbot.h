// harmonyrecomp - dev-only scripted test driver ("bot") for the automated co-op test bed.
//
// Inert unless the environment variable HRMOD_TEST_SCRIPT names a script file, which only
// mod_workspace/tools/bot_test.py sets. Friends' builds never set it, so for them this module
// does nothing: no input override, no extra logging, no network or host-synced changes, and the
// netplay build tag is untouched.
//
// While active, the bot:
//   * owns controller 1: the game's XInputGetState / GetCapabilities wrappers return only the
//     script's synthetic pad (a real controller or keyboard never reaches a bot window), and the
//     other three pads read as unplugged;
//   * runs the script's timed steps on its own thread and logs every step as a "[test]" line;
//   * lets a second instance share the PC (see netplay/gamesock.cpp: the game socket falls back
//     to a free port when another instance holds it).
//
// Script format: TOML, an array of [[step]] tables, each with `do = "<action>"`. Every action
// is listed in the docstring of mod_workspace/tools/bot_test.py (which writes the scripts).
//
// Environment (set by bot_test.py):
//   HRMOD_TEST_SCRIPT       script path (required, turns the driver on)
//   HRMOD_TEST_BOT          this bot's name, used in logs and barrier files
//   HRMOD_TEST_BOTS         number of bots taking part in barriers (`sync` steps)
//   HRMOD_TEST_SYNC_DIR     shared folder for barrier files
//   HRMOD_TEST_FORCE_RELAY  1 = send online traffic through the (local) server, never directly,
//                           so the server's artificial delay applies

#pragma once

#include <cstdint>

namespace harmony::testbot {

// HRMOD_TEST_SCRIPT is set (checked once). Cheap; safe from any thread.
bool Active();

// HRMOD_TEST_FORCE_RELAY=1 while Active().
bool ForceRelay();

// HRMOD_TEST_DROP_SKIP_ACKS=1 while Active(): the host ignores its guests' "Results saved" (stage_flow.cpp), so the
// lobby skip has to give up and go through the lobby.
bool DropSkipAcks();

// Loads the script and starts the step thread (call after netplay::Startup()).
void Start();
void Shutdown();

}  // namespace harmony::testbot
