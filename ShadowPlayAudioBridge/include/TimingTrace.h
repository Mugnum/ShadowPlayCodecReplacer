#pragma once

#include "PacketClock.h"

namespace ShadowPlayAudioBridge
{
	// Opt-in, bounded, timing-only diagnostics. The two encoders share the
	// ring but each has its own input clock, stream id and counters.
	class TimingTrace
	{
	public:
		TimingTrace() noexcept;
		~TimingTrace();
		TimingTrace(const TimingTrace&) = delete;
		TimingTrace& operator=(const TimingTrace&) = delete;

		void Reset() noexcept;
		void Input(UINT frames, bool timed, LONGLONG timestamp) noexcept;
		void Output(const PacketTiming& timing) noexcept;
		LONGLONG StartEncode() const noexcept;
		void EndEncode(LONGLONG start, HRESULT result) noexcept;

	private:
		struct Ring;
		void Log(const char* event, LONGLONG delta = 0, LONGLONG elapsed = 0) const noexcept;

		Ring* ring_ = nullptr;
		DWORD id_ = 0;
		LONGLONG frequency_ = 0;
		LONGLONG frames_ = 0;
		LONGLONG nextSummary_ = 0;
		LONGLONG lastCallback_ = 0;
		LONGLONG inputTime_ = 0;
		std::optional<LONGLONG> expectedInput_;
		std::optional<LONGLONG> expectedOutput_;
		LONGLONG maxEncodeTicks_ = 0;
	};
}
