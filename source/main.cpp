/* Copyright (C) 2021 Wildfire Games.
 * This file is part of 0 A.D.
 *
 * 0 A.D. is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * 0 A.D. is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with 0 A.D.  If not, see <http://www.gnu.org/licenses/>.
 */

/*

This module drives the game when running without Atlas (our integrated
map editor). It receives input and OS messages via SDL and feeds them
into the input dispatcher, where they are passed on to the game GUI and
simulation.
It also contains main(), which either runs the above controller or
that of Atlas depending on commandline parameters.

*/

// not for any PCH effort, but instead for the (common) definitions
// included there.
#define MINIMAL_PCH 2
#include "lib/precompiled.h"

#include "lib/debug.h"
#include "lib/status.h"
#include "lib/secure_crt.h"
#include "lib/frequency_filter.h"
#include "lib/input.h"
#include "lib/ogl.h"
#include "lib/timer.h"
#include "lib/external_libraries/libsdl.h"

#include "ps/ArchiveBuilder.h"
#include "ps/CConsole.h"
#include "ps/CLogger.h"
#include "ps/ConfigDB.h"
#include "ps/Filesystem.h"
#include "ps/Game.h"
#include "ps/Globals.h"
#include "ps/Hotkey.h"
#include "ps/Loader.h"
#include "ps/Mod.h"
#include "ps/ModInstaller.h"
#include "ps/Profile.h"
#include "ps/Profiler2.h"
#include "ps/Pyrogenesis.h"
#include "ps/Replay.h"
#include "ps/TouchInput.h"
#include "ps/UserReport.h"
#include "ps/Util.h"
#include "ps/VideoMode.h"
#include "ps/TaskManager.h"
#include "ps/World.h"
#include "ps/GameSetup/GameSetup.h"
#include "ps/GameSetup/Atlas.h"
#include "ps/GameSetup/Config.h"
#include "ps/GameSetup/CmdLineArgs.h"
#include "ps/GameSetup/Paths.h"
#include "ps/XML/Xeromyces.h"
#include "network/NetClient.h"
#include "network/NetServer.h"
#include "network/NetSession.h"
#include "lobby/IXmppClient.h"
#include "graphics/Camera.h"
#include "graphics/GameView.h"
#include "graphics/TextureManager.h"
#include "gui/GUIManager.h"
#include "renderer/Renderer.h"
#include "rlinterface/RLInterface.h"
#include "scriptinterface/ScriptContext.h"
#include "scriptinterface/ScriptEngine.h"
#include "scriptinterface/ScriptInterface.h"
#include "scriptinterface/JSON.h"
#include "simulation2/Simulation2.h"
#include "simulation2/system/TurnManager.h"
#include "soundmanager/ISoundManager.h"

#if OS_UNIX
#include <iostream>
#include <unistd.h> // geteuid
#endif // OS_UNIX

#if OS_MACOSX
#include "lib/sysdep/os/osx/osx_atlas.h"
#endif

#if MSC_VERSION
#include <process.h>
#define getpid _getpid // Use the non-deprecated function name
#endif

#include <chrono>
#include <thread>

extern CStrW g_UniqueLogPostfix;

// Marks terrain as modified so the minimap can repaint (is there a cleaner way of handling this?)
bool g_GameRestarted = false;

// Determines the lifetime of the mainloop
enum ShutdownType
{
	// The application shall continue the main loop.
	None,

	// The process shall terminate as soon as possible.
	Quit,

	// The engine should be restarted in the same process, for instance to activate different mods.
	Restart,

	// Atlas should be started in the same process.
	RestartAsAtlas
};

static ShutdownType g_Shutdown = ShutdownType::None;

// to avoid redundant and/or recursive resizing, we save the new
// size after VIDEORESIZE messages and only update the video mode
// once per frame.
// these values are the latest resize message, and reset to 0 once we've
// updated the video mode
static int g_ResizedW;
static int g_ResizedH;

static std::chrono::high_resolution_clock::time_point lastFrameTime;

bool IsQuitRequested()
{
	return g_Shutdown == ShutdownType::Quit;
}

void QuitEngine()
{
	g_Shutdown = ShutdownType::Quit;
}

void RestartEngine()
{
	g_Shutdown = ShutdownType::Restart;
}

void StartAtlas()
{
	g_Shutdown = ShutdownType::RestartAsAtlas;
}

// main app message handler
static InReaction MainInputHandler(const SDL_Event_* ev)
{
	switch(ev->ev.type)
	{
	case SDL_WINDOWEVENT:
		switch(ev->ev.window.event)
		{
		case SDL_WINDOWEVENT_ENTER:
			RenderCursor(true);
			break;
		case SDL_WINDOWEVENT_LEAVE:
			RenderCursor(false);
			break;
		case SDL_WINDOWEVENT_RESIZED:
			g_ResizedW = ev->ev.window.data1;
			g_ResizedH = ev->ev.window.data2;
			break;
		case SDL_WINDOWEVENT_MOVED:
			g_VideoMode.UpdatePosition(ev->ev.window.data1, ev->ev.window.data2);
		}
		break;

	case SDL_QUIT:
		QuitEngine();
		break;

	case SDL_DROPFILE:
	{
		char* dropped_filedir = ev->ev.drop.file;
		const Paths paths(g_CmdLineArgs);
		CModInstaller installer(paths.UserData() / "mods", paths.Cache());
		installer.Install(std::string(dropped_filedir), g_ScriptContext, true);
		SDL_free(dropped_filedir);
		if (installer.GetInstalledMods().empty())
			LOGERROR("Failed to install mod %s", dropped_filedir);
		else
		{
			LOGMESSAGE("Installed mod %s", installer.GetInstalledMods().front());
			ScriptInterface modInterface("Engine", "Mod", g_ScriptContext);
			g_Mods.UpdateAvailableMods(modInterface);
			RestartEngine();
		}
		break;
	}

	case SDL_HOTKEYPRESS:
		std::string hotkey = static_cast<const char*>(ev->ev.user.data1);
		if (hotkey == "exit")
		{
			QuitEngine();
			return IN_HANDLED;
		}
		else if (hotkey == "screenshot")
		{
			WriteScreenshot(L".png");
			return IN_HANDLED;
		}
		else if (hotkey == "bigscreenshot")
		{
			int tiles = 4, tileWidth = 256, tileHeight = 256;
			CFG_GET_VAL("screenshot.tiles", tiles);
			CFG_GET_VAL("screenshot.tilewidth", tileWidth);
			CFG_GET_VAL("screenshot.tileheight", tileHeight);
			if (tiles > 0 && tileWidth > 0 && tileHeight > 0)
				WriteBigScreenshot(L".bmp", tiles, tileWidth, tileHeight);
			else
				LOGWARNING("Invalid big screenshot size: tiles=%d tileWidth=%d tileHeight=%d", tiles, tileWidth, tileHeight);
			return IN_HANDLED;
		}
		else if (hotkey == "togglefullscreen")
		{
			g_VideoMode.ToggleFullscreen();
			return IN_HANDLED;
		}
		else if (hotkey == "profile2.toggle")
		{
			g_Profiler2.Toggle();
			return IN_HANDLED;
		}
		break;
	}

	return IN_PASS;
}


// dispatch all pending events to the various receivers.
static void PumpEvents()
{
	ScriptRequest rq(g_GUI->GetScriptInterface());

	PROFILE3("dispatch events");

	SDL_Event_ ev;
	while (in_poll_event(&ev))
	{
		PROFILE2("event");
		if (g_GUI)
		{
			JS::RootedValue tmpVal(rq.cx);
			Script::ToJSVal(rq, &tmpVal, ev);
			std::string data = Script::StringifyJSON(rq, &tmpVal);
			PROFILE2_ATTR("%s", data.c_str());
		}
		in_dispatch_event(&ev);
	}

	g_TouchInput.Frame();
}

/**
 * Optionally throttle the render frequency in order to
 * prevent 100% workload of the currently used CPU core.
 */
inline static void LimitFPS()
{
	if (g_VideoMode.IsVSyncEnabled())
		return;

	double fpsLimit = 0.0;
	CFG_GET_VAL(g_Game && g_Game->IsGameStarted() ? "adaptivefps.session" : "adaptivefps.menu", fpsLimit);

	// Keep in sync with options.json
	if (fpsLimit < 20.0 || fpsLimit >= 100.0)
		return;

	double wait = 1000.0 / fpsLimit -
		std::chrono::duration_cast<std::chrono::microseconds>(
			std::chrono::high_resolution_clock::now() - lastFrameTime).count() / 1000.0;

	if (wait > 0.0)
		SDL_Delay(wait);

	lastFrameTime = std::chrono::high_resolution_clock::now();
}

/**
 * tx1-mainline: even frame pacing. With vsync on and pacing.refreshes = N (config), each frame is shown for
 * exactly N of the display's refreshes: the swap is issued only once the refresh before the frame's own has
 * passed, counted by GLX_SGI_video_sync. (A swap interval of N would do the same, but NVIDIA's L4T driver only
 * takes 0 or 1.) A frame not ready in time is shown on the next refresh, and pacing goes on from there.
 * The counter is polled, not waited on: it stops while the display is blanked, and the game must not stop
 * with it. pacing.log = true prints each frame that was late or close to it, and every 1800 frames the work
 * per kind of frame (what CGame::GetFrameWork says its update carried).
 */
static double g_FrameStartTime = 0.0;

/**
 * tx1-mainline: for pacing.displaylog = <file>, each frame's estimated display interval in microseconds and
 * what its update carried, one frame per line. A frame is shown at the first refresh after both its swap and
 * the end of its drawing on the GPU (a GL_TIMESTAMP query, read four frames later). The refresh times come from
 * the counter polling in PaceFrame.
 */
class DisplayLog
{
public:
	bool Init(const std::string& path)
	{
		m_File = fopen(path.c_str(), "w");
		m_GenQueries = reinterpret_cast<void (*)(int, unsigned int*)>(SDL_GL_GetProcAddress("glGenQueries"));
		m_QueryCounter = reinterpret_cast<void (*)(unsigned int, unsigned int)>(SDL_GL_GetProcAddress("glQueryCounter"));
		m_GetQueryResult = reinterpret_cast<void (*)(unsigned int, unsigned int, u64*)>(SDL_GL_GetProcAddress("glGetQueryObjectui64v"));
		m_GetInteger64 = reinterpret_cast<void (*)(unsigned int, i64*)>(SDL_GL_GetProcAddress("glGetInteger64v"));
		if (!m_File || !m_GenQueries || !m_QueryCounter || !m_GetQueryResult || !m_GetInteger64)
			return false;
		m_GenQueries(RING, m_Queries);
		Calibrate();
		return true;
	}

	// Each time the refresh counter is seen to move: the refresh happened at or a little before now.
	void SawRefresh(unsigned int count, double now)
	{
		const double origin = now - count * m_Period;
		if (!m_HaveOrigin || origin < m_Origin || origin > m_Origin + 0.002)   // the earliest sighting, unless it drifted
			m_Origin = origin;
		m_HaveOrigin = true;
	}

	void SetPeriod(double period) { m_Period = period; }

	// Just before the swap; work is what the frame's update carried.
	void BeforeSwap(int work, double now)
	{
		const int slot = m_Frame % RING;
		m_QueryCounter(m_Queries[slot], 0x8E28 /* GL_TIMESTAMP */);
		m_Issued[slot] = now;
		m_Work[slot] = work;
		++m_Frame;
		if (m_Frame % 600 == 0)
			Calibrate();
		if (m_Frame <= DELAY || !m_HaveOrigin)
			return;
		// The frame from DELAY frames ago: its drawing has surely finished by now.
		const int old = (m_Frame - 1 - DELAY) % RING;
		u64 gpu = 0;
		m_GetQueryResult(m_Queries[old], 0x8866 /* GL_QUERY_RESULT */, &gpu);
		const double done = std::max(gpu * 1e-9 + m_GpuToCpu, m_Issued[old]);
		const double shown = m_Origin + std::ceil((done - m_Origin) / m_Period - 0.02) * m_Period;
		if (m_LastShown > 0.0)
			fprintf(m_File, "%lld %d\n", (long long)std::llround((shown - m_LastShown) * 1e6), m_Work[old]);
		m_LastShown = shown;
		if (m_Frame % 256 == 0)
			fflush(m_File);
	}

private:
	void Calibrate()
	{
		i64 gpu = 0;
		const double before = timer_Time();
		m_GetInteger64(0x8E28 /* GL_TIMESTAMP */, &gpu);
		const double after = timer_Time();
		m_GpuToCpu = (before + after) / 2.0 - gpu * 1e-9;
	}

	static constexpr int RING = 8, DELAY = 4;
	FILE* m_File = nullptr;
	void (*m_GenQueries)(int, unsigned int*) = nullptr;
	void (*m_QueryCounter)(unsigned int, unsigned int) = nullptr;
	void (*m_GetQueryResult)(unsigned int, unsigned int, u64*) = nullptr;
	void (*m_GetInteger64)(unsigned int, i64*) = nullptr;
	unsigned int m_Queries[RING] = {};
	double m_Issued[RING] = {};
	int m_Work[RING] = {};
	u64 m_Frame = 0;
	double m_GpuToCpu = 0.0, m_Origin = 0.0, m_Period = 1.0 / 60.0, m_LastShown = 0.0;
	bool m_HaveOrigin = false;
};

static void PaceFrame()
{
	static int refreshes = -1;
	static bool log = false;
	static int (*getVideoSync)(unsigned int*) = nullptr;
	static double period = 1.0 / 60.0;
	static unsigned int target = 0;
	static u64 frames = 0, late = 0, close = 0;
	struct Stats { u64 frames = 0, late = 0, close = 0; double sum = 0.0, max = 0.0; };
	static Stats stats[32];
	static std::unique_ptr<DisplayLog> displayLog;

	if (refreshes < 0)
	{
		refreshes = 0;
		CFG_GET_VAL("pacing.refreshes", refreshes);
		CFG_GET_VAL("pacing.log", log);
		if (refreshes > 0 && g_VideoMode.IsVSyncEnabled())
			getVideoSync = reinterpret_cast<int (*)(unsigned int*)>(SDL_GL_GetProcAddress("glXGetVideoSyncSGI"));
		SDL_DisplayMode mode;
		if (g_VideoMode.GetWindow() && SDL_GetWindowDisplayMode(g_VideoMode.GetWindow(), &mode) == 0 && mode.refresh_rate > 0)
			period = 1.0 / mode.refresh_rate;
		if (!getVideoSync)
			refreshes = 0;
		std::string displayLogPath;
		CFG_GET_VAL("pacing.displaylog", displayLogPath);
		if (refreshes && !displayLogPath.empty())
		{
			displayLog = std::make_unique<DisplayLog>();
			displayLog->SetPeriod(period);
			if (!displayLog->Init(displayLogPath))
				displayLog.reset();
		}
		if (refreshes)
			LOGMESSAGE("Frame pacing: every %d refreshes of %.2f ms", refreshes, period * 1000.0);
		else
			LOGMESSAGE("Frame pacing: off (it needs pacing.refreshes, vsync and GLX_SGI_video_sync)");
	}
	if (refreshes <= 0)
		return;

	PROFILE3("frame pacing");
	unsigned int count;
	if (getVideoSync(&count) != 0)
		return;

	const int work = g_Game && g_Game->IsGameStarted() ? (g_Game->GetFrameWork() & 31) : 0;
	const double workTime = (timer_Time() - g_FrameStartTime) * 1000.0;
	Stats& st = stats[work];
	++frames;
	++st.frames;
	st.sum += workTime;
	st.max = std::max(st.max, workTime);

	if (target == 0 || count >= target || target - count > static_cast<unsigned int>(refreshes) + 1)
	{
		// The first frame, a late one, or the counter stood still or started again (the display was off):
		// show it at the next refresh.
		if (target != 0 && count >= target)
		{
			++late;
			++st.late;
			if (log)
				debug_printf("pacing: frame %llu late by %u refreshes (update %d, %.1f ms); %llu late, %llu close so far\n",
					(unsigned long long)frames, count + 1 - target, work, workTime, (unsigned long long)late, (unsigned long long)close);
		}
		target = count + 1;
	}
	else if (count + 1 >= target)
	{
		// Ready only after the refresh before its own: it is shown in time if the GPU finishes within a refresh.
		++close;
		++st.close;
		if (log)
			debug_printf("pacing: frame %llu close (update %d, %.1f ms)\n", (unsigned long long)frames, work, workTime);
	}

	if (log && frames % 1800 == 0)
	{
		debug_printf("pacing: %llu frames, %llu late, %llu close. By update: ", (unsigned long long)frames, (unsigned long long)late, (unsigned long long)close);
		for (int i = 0; i < 32; ++i)
			if (stats[i].frames)
				debug_printf("[%d] %llu frames avg %.1f max %.1f ms, %llu late %llu close; ", i, (unsigned long long)stats[i].frames,
					stats[i].sum / stats[i].frames, stats[i].max, (unsigned long long)stats[i].late, (unsigned long long)stats[i].close);
		debug_printf("\n");
	}

	const double giveUp = timer_Time() + (target - count) * period + 0.004;
	while (count + 1 < target)
	{
		if (timer_Time() > giveUp)
		{
			target = 0;   // the counter stopped: unpaced until it moves again
			return;
		}
		std::this_thread::sleep_for(std::chrono::microseconds(500));
		const unsigned int before = count;
		if (getVideoSync(&count) != 0)
			return;
		if (displayLog && count != before)
			displayLog->SawRefresh(count, timer_Time());
	}
	if (displayLog)
		displayLog->BeforeSwap(work, timer_Time());
	target += refreshes;
}

static int ProgressiveLoad()
{
	PROFILE3("progressive load");

	wchar_t description[100];
	int progress_percent;
	try
	{
		Status ret = LDR_ProgressiveLoad(10e-3, description, ARRAY_SIZE(description), &progress_percent);
		switch(ret)
		{
			// no load active => no-op (skip code below)
		case INFO::OK:
			return 0;
			// current task didn't complete. we only care about this insofar as the
			// load process is therefore not yet finished.
		case ERR::TIMED_OUT:
			break;
			// just finished loading
		case INFO::ALL_COMPLETE:
			g_Game->ReallyStartGame();
			wcscpy_s(description, ARRAY_SIZE(description), L"Game is starting..");
			// LDR_ProgressiveLoad returns L""; set to valid text to
			// avoid problems in converting to JSString
			break;
			// error!
		default:
			WARN_RETURN_STATUS_IF_ERR(ret);
			// can't do this above due to legit ERR::TIMED_OUT
			break;
		}
	}
	catch (PSERROR_Game_World_MapLoadFailed& e)
	{
		// Map loading failed

		// Call script function to do the actual work
		//	(delete game data, switch GUI page, show error, etc.)
		CancelLoad(CStr(e.what()).FromUTF8());
	}

	GUI_DisplayLoadProgress(progress_percent, description);
	return 0;
}


static void RendererIncrementalLoad()
{
	PROFILE3("renderer incremental load");

	const double maxTime = 0.1f;

	double startTime = timer_Time();
	bool more;
	do {
		more = g_Renderer.GetTextureManager().MakeProgress();
	}
	while (more && timer_Time() - startTime < maxTime);
}

static void Frame()
{
	g_FrameStartTime = timer_Time();   // tx1-mainline: for the frame pacer's log
	g_Profiler2.RecordFrameStart();
	PROFILE2("frame");
	g_Profiler2.IncrementFrameNumber();
	PROFILE2_ATTR("%d", g_Profiler2.GetFrameNumber());

	ogl_WarnIfError();

	// get elapsed time
	const double time = timer_Time();
	g_frequencyFilter->Update(time);
	// .. old method - "exact" but contains jumps
#if 0
	static double last_time;
	const double time = timer_Time();
	const float TimeSinceLastFrame = (float)(time-last_time);
	last_time = time;
	ONCE(return);	// first call: set last_time and return

	// .. new method - filtered and more smooth, but errors may accumulate
#else
	const float realTimeSinceLastFrame = 1.0 / g_frequencyFilter->SmoothedFrequency();
#endif
	ENSURE(realTimeSinceLastFrame > 0.0f);

	// Decide if update is necessary
	bool need_update = true;

	// If we are not running a multiplayer game, disable updates when the game is
	// minimized or out of focus and relinquish the CPU a bit, in order to make
	// debugging easier.
	if (g_PauseOnFocusLoss && !g_NetClient && !g_app_has_focus)
	{
		PROFILE3("non-focus delay");
		need_update = false;
		// don't use SDL_WaitEvent: don't want the main loop to freeze until app focus is restored
		SDL_Delay(10);
	}

	// this scans for changed files/directories and reloads them, thus
	// allowing hotloading (changes are immediately assimilated in-game).
	ReloadChangedFiles();

	ProgressiveLoad();

	RendererIncrementalLoad();

	PumpEvents();

	// if the user quit by closing the window, the GL context will be broken and
	// may crash when we call Render() on some drivers, so leave this loop
	// before rendering
	if (g_Shutdown != ShutdownType::None)
		return;

	// respond to pumped resize events
	if (g_ResizedW || g_ResizedH)
	{
		g_VideoMode.ResizeWindow(g_ResizedW, g_ResizedH);
		g_ResizedW = g_ResizedH = 0;
	}

	if (g_NetClient)
		g_NetClient->Poll();

	ogl_WarnIfError();

	g_GUI->TickObjects();

	ogl_WarnIfError();

	if (g_RLInterface)
		g_RLInterface->TryApplyMessage();

	if (g_Game && g_Game->IsGameStarted() && need_update)
	{
		if (!g_RLInterface)
			g_Game->Update(realTimeSinceLastFrame);

		g_Game->GetView()->Update(float(realTimeSinceLastFrame));
	}

	// Keep us connected to any XMPP servers
	if (g_XmppClient)
		g_XmppClient->recv();

	g_UserReporter.Update();

	g_Console->Update(realTimeSinceLastFrame);
	ogl_WarnIfError();

	if (g_SoundManager)
		g_SoundManager->IdleTask();

	if (ShouldRender())
	{
		Render();

		{
			PaceFrame();
			PROFILE3("swap buffers");
			SDL_GL_SwapWindow(g_VideoMode.GetWindow());
			ogl_WarnIfError();
		}

		g_Renderer.OnSwapBuffers();
	}

	g_Profiler.Frame();

	g_GameRestarted = false;

	LimitFPS();
}

static void NonVisualFrame()
{
	g_Profiler2.RecordFrameStart();
	PROFILE2("frame");
	g_Profiler2.IncrementFrameNumber();
	PROFILE2_ATTR("%d", g_Profiler2.GetFrameNumber());

	static u32 turn = 0;
	debug_printf("Turn %u (%u)...\n", turn++, DEFAULT_TURN_LENGTH);

	g_Game->GetSimulation2()->Update(DEFAULT_TURN_LENGTH);

	g_Profiler.Frame();

	if (g_Game->IsGameFinished())
		QuitEngine();
}

static void MainControllerInit()
{
	// add additional input handlers only needed by this controller:

	// must be registered after gui_handler. Should mayhap even be last.
	in_add_handler(MainInputHandler);
}

static void MainControllerShutdown()
{
	in_reset_handlers();
}

static void StartRLInterface(CmdLineArgs args)
{
	std::string server_address;
	CFG_GET_VAL("rlinterface.address", server_address);

	if (!args.Get("rl-interface").empty())
		server_address = args.Get("rl-interface");

	g_RLInterface = std::make_unique<RL::Interface>(server_address.c_str());
	debug_printf("RL interface listening on %s\n", server_address.c_str());
}

// moved into a helper function to ensure args is destroyed before
// exit(), which may result in a memory leak.
static void RunGameOrAtlas(int argc, const char* argv[])
{
	CmdLineArgs args(argc, argv);

	g_CmdLineArgs = args;

	if (args.Has("version"))
	{
		debug_printf("Pyrogenesis %s\n", engine_version);
		return;
	}

	if (args.Has("autostart-nonvisual") && args.Get("autostart").empty() && !args.Has("rl-interface"))
	{
		LOGERROR("-autostart-nonvisual cant be used alone. A map with -autostart=\"TYPEDIR/MAPNAME\" is needed.");
		return;
	}

	if (args.Has("unique-logs"))
		g_UniqueLogPostfix = L"_" + std::to_wstring(std::time(nullptr)) + L"_" + std::to_wstring(getpid());

	const bool isVisualReplay = args.Has("replay-visual");
	const bool isNonVisualReplay = args.Has("replay");
	const bool isNonVisual = args.Has("autostart-nonvisual");
	const bool isUsingRLInterface = args.Has("rl-interface");

	const OsPath replayFile(
		isVisualReplay ? args.Get("replay-visual") :
		isNonVisualReplay ? args.Get("replay") : "");

	if (isVisualReplay || isNonVisualReplay)
	{
		if (!FileExists(replayFile))
		{
			debug_printf("ERROR: The requested replay file '%s' does not exist!\n", replayFile.string8().c_str());
			return;
		}
		if (DirectoryExists(replayFile))
		{
			debug_printf("ERROR: The requested replay file '%s' is a directory!\n", replayFile.string8().c_str());
			return;
		}
	}

	std::vector<OsPath> modsToInstall;
	for (const CStr& arg : args.GetArgsWithoutName())
	{
		const OsPath modPath(arg);
		if (!CModInstaller::IsDefaultModExtension(modPath.Extension()))
		{
			debug_printf("Skipping file '%s' which does not have a mod file extension.\n", modPath.string8().c_str());
			continue;
		}
		if (!FileExists(modPath))
		{
			debug_printf("ERROR: The mod file '%s' does not exist!\n", modPath.string8().c_str());
			continue;
		}
		if (DirectoryExists(modPath))
		{
			debug_printf("ERROR: The mod file '%s' is a directory!\n", modPath.string8().c_str());
			continue;
		}
		modsToInstall.emplace_back(std::move(modPath));
	}

	// We need to initialize SpiderMonkey and libxml2 in the main thread before
	// any thread uses them. So initialize them here before we might run Atlas.
	ScriptEngine scriptEngine;
	CXeromyces::Startup();

	// Initialise the global task manager at this point (JS & Profiler2 are set up).
	Threading::TaskManager::Initialise();

	if (ATLAS_RunIfOnCmdLine(args, false))
	{
		CXeromyces::Terminate();
		return;
	}

	if (isNonVisualReplay)
	{
		Paths paths(args);
		g_VFS = CreateVfs();
		// Mount with highest priority, we don't want mods overwriting this.
		g_VFS->Mount(L"cache/", paths.Cache(), VFS_MOUNT_ARCHIVABLE, VFS_MAX_PRIORITY);

		{
			CReplayPlayer replay;
			replay.Load(replayFile);
			replay.Replay(
				args.Has("serializationtest"),
				args.Has("rejointest") ? args.Get("rejointest").ToInt() : -1,
				args.Has("ooslog"),
				!args.Has("hashtest-full") || args.Get("hashtest-full") == "true",
				args.Has("hashtest-quick") && args.Get("hashtest-quick") == "true");
		}

		g_VFS.reset();

		CXeromyces::Terminate();
		return;
	}

	// run in archive-building mode if requested
	if (args.Has("archivebuild"))
	{
		Paths paths(args);

		OsPath mod(args.Get("archivebuild"));
		OsPath zip;
		if (args.Has("archivebuild-output"))
			zip = args.Get("archivebuild-output");
		else
			zip = mod.Filename().ChangeExtension(L".zip");

		CArchiveBuilder builder(mod, paths.Cache());

		// Add mods provided on the command line
		// NOTE: We do not handle mods in the user mod path here
		std::vector<CStr> mods = args.GetMultiple("mod");
		for (size_t i = 0; i < mods.size(); ++i)
			builder.AddBaseMod(paths.RData()/"mods"/mods[i]);

		builder.Build(zip, args.Has("archivebuild-compress"));

		CXeromyces::Terminate();
		return;
	}

	const double res = timer_Resolution();
	g_frequencyFilter = CreateFrequencyFilter(res, 30.0);

	// run the game
	int flags = INIT_MODS;
	do
	{
		g_Shutdown = ShutdownType::None;

		if (!Init(args, flags))
		{
			flags &= ~INIT_MODS;
			Shutdown(SHUTDOWN_FROM_CONFIG);
			continue;
		}

		std::vector<CStr> installedMods;
		if (!modsToInstall.empty())
		{
			Paths paths(args);
			CModInstaller installer(paths.UserData() / "mods", paths.Cache());

			// Install the mods without deleting the pyromod files
			for (const OsPath& modPath : modsToInstall)
			{
				CModInstaller::ModInstallationResult result = installer.Install(modPath, g_ScriptContext, true);
				if (result != CModInstaller::ModInstallationResult::SUCCESS)
					LOGERROR("Failed to install '%s'", modPath.string8().c_str());
			}

			installedMods = installer.GetInstalledMods();

			ScriptInterface modInterface("Engine", "Mod", g_ScriptContext);
			g_Mods.UpdateAvailableMods(modInterface);
		}

		if (isNonVisual)
		{
			InitNonVisual(args);
			if (isUsingRLInterface)
				StartRLInterface(args);

			while (g_Shutdown == ShutdownType::None)
			{
				if (isUsingRLInterface)
					g_RLInterface->TryApplyMessage();
				else
					NonVisualFrame();
			}
		}
		else
		{
			InitGraphics(args, 0, installedMods);
			MainControllerInit();
			if (isUsingRLInterface)
				StartRLInterface(args);
			while (g_Shutdown == ShutdownType::None)
				Frame();
		}

		// Do not install mods again in case of restart (typically from the mod selector)
		modsToInstall.clear();

		Shutdown(0);
		MainControllerShutdown();
		flags &= ~INIT_MODS;

	} while (g_Shutdown == ShutdownType::Restart);

#if OS_MACOSX
	if (g_Shutdown == ShutdownType::RestartAsAtlas)
		startNewAtlasProcess(g_Mods.GetEnabledMods());
#else
	if (g_Shutdown == ShutdownType::RestartAsAtlas)
		ATLAS_RunIfOnCmdLine(args, true);
#endif

	Threading::TaskManager::Instance().ClearQueue();
	CXeromyces::Terminate();
}

#if OS_ANDROID
// In Android we compile the engine as a shared library, not an executable,
// so rename main() to a different symbol that the wrapper library can load
#undef main
#define main pyrogenesis_main
extern "C" __attribute__((visibility ("default"))) int main(int argc, char* argv[]);
#endif

extern "C" int main(int argc, char* argv[])
{
#if OS_UNIX
	// Don't allow people to run the game with root permissions,
	//	because bad things can happen, check before we do anything
	if (geteuid() == 0)
	{
		std::cerr << "********************************************************\n"
				  << "WARNING: Attempted to run the game with root permission!\n"
				  << "This is not allowed because it can alter home directory \n"
				  << "permissions and opens your system to vulnerabilities.   \n"
				  << "(You received this message because you were either      \n"
				  <<"  logged in as root or used e.g. the 'sudo' command.)    \n"
				  << "********************************************************\n\n";
		return EXIT_FAILURE;
	}
#endif // OS_UNIX

	EarlyInit();	// must come at beginning of main

	RunGameOrAtlas(argc, const_cast<const char**>(argv));

	// Shut down profiler initialised by EarlyInit
	g_Profiler2.Shutdown();

	return EXIT_SUCCESS;
}
