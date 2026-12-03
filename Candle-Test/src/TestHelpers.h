#pragma once

// Engine-aware helpers shared by the tests. TestFramework.h stays engine-free; anything that needs
// Candle types lives here.

#include "TestFramework.h"

#include <Candle.h>
#include <Candle/Core/Job/JobSystem.h>
#include <Candle/Core/LogSink.h>
#include <Candle/Debug/DebugDraw.h>

#include <imgui.h>

#include <array>
#include <atomic>
#include <filesystem>
#include <format>
#include <latch>
#include <optional>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace Candle::Test {

	// Counts constructions and destructions so ownership tests can assert "deleted exactly once".
	// Static counters, so every test must call Reset() first. Test-body thread only.
	struct LifetimeCounter
	{
		inline static int s_Constructed = 0;
		inline static int s_Destroyed = 0;
		static void Reset() { s_Constructed = 0; s_Destroyed = 0; }
		static int Alive() { return s_Constructed - s_Destroyed; }

		explicit LifetimeCounter(int value = 0) : Value(value) { ++s_Constructed; }
		virtual ~LifetimeCounter() { ++s_Destroyed; }

		int Value;
	};

	struct DerivedLifetimeCounter : LifetimeCounter
	{
		inline static int s_DerivedDestroyed = 0;
		using LifetimeCounter::LifetimeCounter;
		~DerivedLifetimeCounter() override { ++s_DerivedDestroyed; }
	};

	// The SharedPtr flavour. The destroy counter is atomic because the last release, and therefore
	// the delete, can happen on any thread in the stress tests.
	struct SharedCounter : SharedResource
	{
		inline static std::atomic<int> s_Destroyed = 0;
		static void Reset() { s_Destroyed = 0; }

		explicit SharedCounter(int value = 0) : Value(value) {}
		~SharedCounter() override { s_Destroyed.fetch_add(1, std::memory_order_relaxed); }

		int Value;
	};

	struct DerivedSharedCounter : SharedCounter
	{
		using SharedCounter::SharedCounter;
	};

	struct UnrelatedSharedCounter : SharedCounter
	{
		using SharedCounter::SharedCounter;
	};

	// Collects every record the drain thread hands it into a vector the caller owns.
	// Threading: Write runs on the drain thread. The caller may read the vector only after a
	// successful Logger::Flush() (its handshake orders the writes before the read) or after Shutdown.
	class CaptureSink : public LogSink
	{
	public:
		explicit CaptureSink(std::vector<LogRecord>& out) : m_Out(out) {}

		void Write(const LogRecord* records, size_t count) override { m_Out.insert(m_Out.end(), records, records + count); }
		void Flush() override {}

	private:
		std::vector<LogRecord>& m_Out;
	};

	// The full text of the message whose first part is records[first], with its continuation records rejoined.
	inline std::string JoinedMessage(const std::vector<LogRecord>& records, size_t first)
	{
		std::string message = records[first].Message;
		for (size_t i = first; records[i].HasNext && i + 1 < records.size(); ++i)
			message += records[i + 1].Message;
		return message;
	}

	// Owns one Logger Init/Shutdown cycle with a CaptureSink and no console output. Restores the
	// default level and mask afterwards, because both are process-wide statics.
	class LoggerFixture
	{
	public:
		explicit LoggerFixture(LogLevel level = LogLevel::Trace, uint16_t channelMask = 0xFFFF)
		{
			Logger::AddSink(ScopedPtr<CaptureSink>::Create(Records));

			LoggerSpecification spec;
			spec.Level = level;
			spec.ChannelMask = channelMask;
			spec.LogToConsole = false;
			spec.LogToFile = false;
			Logger::Init(spec);
		}

		~LoggerFixture()
		{
			Logger::Shutdown();
			Logger::SetLevel(LogLevel::Info);
			Logger::SetChannelMask(0xFFFF);
		}

		LoggerFixture(const LoggerFixture&) = delete;
		LoggerFixture& operator=(const LoggerFixture&) = delete;

		// Read only after Logger::Flush() returned true, or after this fixture is destroyed.
		std::vector<LogRecord> Records;
	};

	// Starts threadCount threads that all wait on a latch and then call fn(threadIndex) together,
	// which maximises contention. Returns once every thread has joined.
	template<typename Fn>
	void RunConcurrently(int threadCount, Fn&& fn)
	{
		std::latch start(threadCount);
		std::vector<std::jthread> threads;
		threads.reserve(threadCount);

		for (int i = 0; i < threadCount; ++i)
			threads.emplace_back([&, i] { start.arrive_and_wait(); fn(i); });
	}

	// Enough threads to contend on any desktop, without oversubscribing a small CI box too badly.
	inline int StressThreadCount()
	{
		const uint32_t hardware = Platform::QueryCPUTopology().NumLogicalCores;
		return static_cast<int>(std::clamp(hardware, 4u, 16u));
	}

	// ImGui reads and writes imgui.ini in the working directory, which for the tests is the repo root and its checked-in
	// layout. The context exists once a GuiSystem is built, and the file is only touched once a frame has run.
	inline void KeepImGuiOffDisk()
	{
		if (ImGui::GetCurrentContext())
			ImGui::GetIO().IniFilename = nullptr;
	}

	// One of each InputEvent alternative, split the way GuiSystem routes them to ImGui's two capture flags.
	inline const std::array<InputEvent, 2> kKeyEvents = { KeyPressedEvent{ KeyCode::A }, KeyReleasedEvent{ KeyCode::A } };
	inline const std::array<InputEvent, 4> kMouseEvents = {
		MouseButtonPressedEvent{ MouseButton::Left },
		MouseButtonReleasedEvent{ MouseButton::Left },
		MouseMoveEvent{ .Position = { 10.0f, 20.0f }, .Delta = { 1.0f, 2.0f } },
		MouseWheelEvent{ .Delta = { 0.0f, 1.0f }, .Ticks = { 0, 1 } } };

	// An Application with no-op hooks, for tests that drive Run() directly. A windowed one runs ImGui, kept off disk.
	class TestApplication : public Application
	{
	public:
		using Application::Application;
		void OnInit(ApplicationContext context) override { KeepImGuiOffDisk(); }
		void OnUpdate(UpdateContext context) override {}
		void OnShutdown() override {}
	};

	// Application owns a Logger Init/Shutdown cycle; keep it silent and off disk. Headless unless a
	// test opts in, so the unit suite never needs a display.
	inline ApplicationSpecification QuietSpec()
	{
		ApplicationSpecification spec;
		spec.AppInfo.Name = "Candle-Test";
		spec.Headless = true;
		spec.LoggerSpec.Level = LogLevel::Warn;
		spec.LoggerSpec.LogToConsole = false;
		spec.LoggerSpec.LogToFile = false;
		return spec;
	}

	// Level and mask are process-wide statics that Application sets and never restores.
	inline void RestoreLoggerDefaults()
	{
		Logger::SetLevel(LogLevel::Info);
		Logger::SetChannelMask(0xFFFF);
	}

	inline WindowSpecification TestWindowSpec(uint32_t width = 640, uint32_t height = 480)
	{
		WindowSpecification spec;
		spec.Title = "Candle-Test";
		spec.Width = width;
		spec.Height = height;
		return spec;
	}

	// QuietSpec with a window, which also brings up a render device and the GUI
	inline ApplicationSpecification WindowedSpec()
	{
		ApplicationSpecification spec = QuietSpec();
		spec.Headless = false;
		spec.WindowSpec = TestWindowSpec();
		return spec;
	}

	// A windowed app needs the windowing backend, which can't start without a desktop session; skip there rather than fail.
	// The backend is probed on its own, because the app also creates a render device, and its failures must fail the test.
	template<typename App>
	void EmplaceWindowedApp(std::optional<App>& app, const ApplicationSpecification& spec = WindowedSpec())
	{
		auto windowing = Platform::InitWindowing();
		if (!windowing)
			CDL_SKIP(std::format("windowing unavailable: {}", windowing.error()));
		Platform::ShutdownWindowing();

		try { app.emplace(spec); }
		catch (...)
		{
			RestoreLoggerDefaults();
			throw;
		}
	}

	// Runs the windowing backend for one test, skipping rather than failing where there is no display.
	struct WindowingBackend
	{
		WindowingBackend()
		{
			auto windowing = Platform::InitWindowing();
			if (!windowing)
				CDL_SKIP(std::format("windowing unavailable: {}", windowing.error()));
		}
		~WindowingBackend() { Platform::ShutdownWindowing(); }

		WindowingBackend(const WindowingBackend&) = delete;
		WindowingBackend& operator=(const WindowingBackend&) = delete;
	};

	// Dist compiles the DebugDraw calls out, so a test that draws through them has nothing to check there
	inline void SkipUnlessDebugDrawEnabled()
	{
#if !CDL_DEBUG_DRAW_ENABLED
		CDL_SKIP("debug draw is compiled out in this configuration");
#endif
	}

	// A fresh directory under the system temp path, deleted with its contents on destruction. std::filesystem,
	// because Platform has no temp-path or directory calls. Test-body thread only.
	class TempDirectory
	{
	public:
		TempDirectory()
			: m_Path(std::filesystem::temp_directory_path() /
				std::format("Candle-Test-{}-{}", Platform::GetTick().Value, s_Next.fetch_add(1)))
		{
			std::filesystem::create_directories(m_Path);
		}

		~TempDirectory()
		{
			std::error_code ignored;
			std::filesystem::remove_all(m_Path, ignored);
		}

		TempDirectory(const TempDirectory&) = delete;
		TempDirectory& operator=(const TempDirectory&) = delete;

		const std::filesystem::path& Path() const { return m_Path; }
		std::filesystem::path operator/(const std::filesystem::path& name) const { return m_Path / name; }

	private:
		inline static std::atomic<uint32_t> s_Next = 0;
		std::filesystem::path m_Path;
	};

	// Stopped on scope exit, including when a CHECK throws, so declare it before anything that kicks jobs into it.
	// Heap-allocated because the run-slot table is several hundred KB.
	class StartedJobSystem
	{
	public:
		StartedJobSystem() : m_System(ScopedPtr<JobSystem>::Create()) { m_System->Start(); }
		~StartedJobSystem() { m_System->Stop(); }

		StartedJobSystem(const StartedJobSystem&) = delete;
		StartedJobSystem& operator=(const StartedJobSystem&) = delete;

		JobSystem& Get() const { return *m_System; }

	private:
		ScopedPtr<JobSystem> m_System;
	};

}
