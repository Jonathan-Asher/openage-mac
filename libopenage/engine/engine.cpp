// Copyright 2023-2026 the openage authors. See copying.md for legal info.

#include "engine.h"

#include "log/log.h"
#include "log/message.h"

#include "cvar/cvar.h"
#include "gamestate/simulation.h"
#include "presenter/presenter.h"
#include "time/time_loop.h"


namespace openage::engine {

Engine::Engine(mode mode,
               const util::Path &root_dir,
               const std::vector<std::string> &mods,
               const renderer::window_settings &window_settings) :
	running{true},
	run_mode{mode},
	root_dir{root_dir},
	threads{} {
	log::log(INFO
	         << "launching engine with root directory"
	         << root_dir);

	// read and apply the configuration files
	this->cvar_manager = std::make_shared<cvar::CVarManager>(this->root_dir["cfg"]);
	cvar_manager->load_all();

	// time loop
	this->time_loop = std::make_shared<time::TimeLoop>();

	// game simulation
	// this is run in the main thread
	this->simulation = std::make_shared<gamestate::GameSimulation>(this->root_dir,
	                                                               this->cvar_manager,
	                                                               this->time_loop);
	this->simulation->set_modpacks(mods);

	// presenter (optional)
	if (this->run_mode == mode::FULL) {
		this->presenter = std::make_shared<presenter::Presenter>(this->root_dir,
		                                                         this->simulation,
		                                                         this->time_loop);
	}

	// spawn thread to run time loop
	this->threads.emplace_back([&]() {
		this->time_loop->run();

		this->time_loop.reset();
	});

	// if presenter is used, run it in a separate thread
	//
	// on macOS this is not possible: AppKit (used by Qt's cocoa platform
	// plugin) only allows windowing and event processing on the process
	// main thread. the presenter is run from loop() there instead.
#ifndef __APPLE__
	if (this->run_mode == mode::FULL) {
		this->threads.emplace_back([&]() {
			this->presenter->run(window_settings);

			// Make sure that the presenter gets destructed in the same thread
			// otherwise OpenGL complains about missing contexts
			this->presenter.reset();
			this->running = false;
		});
	}
#else
	this->window_settings = window_settings;
#endif

	log::log(INFO << "Using " << this->threads.size() + 1 << " threads "
	              << "(" << std::jthread::hardware_concurrency() << " available)");
}

void Engine::loop() {
#ifdef __APPLE__
	if (this->run_mode == mode::FULL) {
		// keep local references so the subsystems stay alive and reachable
		// even while the worker threads reset the engine's own members
		auto simulation = this->simulation;
		auto time_loop = this->time_loop;

		// run the game simulation in a background thread instead of the
		// main thread, which the presenter occupies on this platform
		this->threads.emplace_back([&]() {
			this->simulation->run();

			// After stopping, clean up the simulation
			this->simulation.reset();
		});

		// the presenter must run on the process main thread on macOS
		// (it stops the simulation and the time loop on window close)
		try {
			this->presenter->run(this->window_settings);
		}
		catch (...) {
			// stop the subsystems so the worker threads exit, and join
			// them before stack unwinding destroys the engine members
			// they are still using
			simulation->stop();
			time_loop->stop();
			this->join_threads();
			this->presenter.reset();
			this->running = false;
			throw;
		}

		// Make sure that the presenter gets destructed in the same thread
		// otherwise OpenGL complains about missing contexts
		this->presenter.reset();

		// the worker threads must not outlive loop(): they reference
		// engine members that are destroyed when the engine goes away
		this->join_threads();
		this->running = false;
		return;
	}
#endif

	// Run the main game simulation loop:
	this->simulation->run();

	// After stopping, clean up the simulation
	this->simulation.reset();
	if (this->run_mode != mode::FULL) {
		this->running = false;
	}
}

void Engine::join_threads() {
	for (auto &thread : this->threads) {
		if (thread.joinable()) {
			thread.join();
		}
	}
}

} // namespace openage::engine
