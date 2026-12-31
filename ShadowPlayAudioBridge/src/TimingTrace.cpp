#include "TimingTrace.h"

#include <cstring>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace ShadowPlayAudioBridge
{
	namespace
	{
		constexpr DWORD kEntries = 4096;
		constexpr LONGLONG kReportGap = 200000; // 20 ms, diagnostic only
		LONG nextStreamId = 0;

		LONGLONG Counter() noexcept
		{
			LARGE_INTEGER value{};
			QueryPerformanceCounter(&value);
			return value.QuadPart;
		}
	}

	// Binary layout shared with scripts/Read-Timing.ps1. Publish sequence last.
	struct TimingTrace::Ring
	{
		struct Entry
		{
			LONG64 sequence;
			FILETIME utc;
			DWORD pid;
			DWORD stream;
			char event[8];
			LONGLONG frames;
			LONGLONG inputTime;
			LONGLONG delta;
			LONGLONG elapsed;
		};
		static_assert(sizeof(Entry) == 64);

		LONG64 cursor;
		Entry entries[kEntries];
	};

	TimingTrace::TimingTrace() noexcept
	{
		wchar_t path[MAX_PATH]{};
		DWORD n = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, MAX_PATH);
		constexpr wchar_t suffix[] = L".timing";
		if (!n || n + ARRAYSIZE(suffix) > MAX_PATH) return;
		std::memcpy(path + n, suffix, sizeof(suffix));

		// Only the user creates the marker. Never create files unconditionally
		// in a process that loaded the bridge.
		HANDLE file = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
			OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (file == INVALID_HANDLE_VALUE) return;

		LARGE_INTEGER size{};
		HANDLE mapping = nullptr;
		if (GetFileSizeEx(file, &size) && (size.QuadPart == 0 || size.QuadPart == sizeof(Ring)))
			mapping = CreateFileMappingW(file, nullptr, PAGE_READWRITE, 0, sizeof(Ring), nullptr);
		CloseHandle(file);
		if (!mapping) return;
		ring_ = static_cast<Ring*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(Ring)));
		CloseHandle(mapping);
		LARGE_INTEGER frequency{};
		QueryPerformanceFrequency(&frequency);
		frequency_ = frequency.QuadPart;
		id_ = InterlockedIncrement(&nextStreamId);
	}

	TimingTrace::~TimingTrace()
	{
		if (ring_) UnmapViewOfFile(ring_);
	}

	void TimingTrace::Log(const char* event, LONGLONG delta, LONGLONG elapsed) const noexcept
	{
		const auto seq = InterlockedIncrement64(&ring_->cursor);
		auto& entry = ring_->entries[static_cast<ULONGLONG>(seq) % kEntries];
		InterlockedExchange64(&entry.sequence, 0);
		GetSystemTimePreciseAsFileTime(&entry.utc);
		entry.pid = GetCurrentProcessId();
		entry.stream = id_;
		strcpy_s(entry.event, event);
		entry.frames = frames_;
		entry.inputTime = inputTime_;
		entry.delta = delta;
		entry.elapsed = elapsed;
		InterlockedExchange64(&entry.sequence, seq);
	}

	void TimingTrace::Reset() noexcept
	{
		if (ring_ && frames_) Log("reset");
		frames_ = nextSummary_ = lastCallback_ = inputTime_ = maxEncodeTicks_ = 0;
		expectedInput_.reset();
		expectedOutput_.reset();
	}

	void TimingTrace::Input(UINT frames, bool timed, LONGLONG timestamp) noexcept
	{
		if (!ring_ || !frames) return;
		const auto now = Counter();
		const auto elapsed = lastCallback_ ? (now - lastCallback_) * 10000000 / frequency_ : 0;
		lastCallback_ = now;
		inputTime_ = timed ? timestamp : -1;
		const auto delta = timed && expectedInput_ ? timestamp - *expectedInput_ : 0;
		if (delta >= kReportGap || delta <= -kReportGap || elapsed >= 500000)
			Log("input", delta, elapsed);

		if (frames_ >= nextSummary_)
		{
			Log(frames_ ? "summary" : "start", 0, maxEncodeTicks_);
			maxEncodeTicks_ = 0;
			nextSummary_ = frames_ + Settings::kSampleRate * 60;
		}
		if (timed) expectedInput_ = timestamp;
		if (expectedInput_) *expectedInput_ += PacketClock::Ticks(frames);
		frames_ += frames;
	}

	void TimingTrace::Output(const PacketTiming& timing) noexcept
	{
		if (!ring_ || !timing.timestamp) return;
		if (!expectedOutput_) Log("first");
		const auto delta = expectedOutput_ ? *timing.timestamp - *expectedOutput_ : 0;
		if (delta >= kReportGap || delta <= -kReportGap) Log("output", delta);
		expectedOutput_ = *timing.timestamp + timing.duration;
	}

	LONGLONG TimingTrace::StartEncode() const noexcept
	{
		return ring_ ? Counter() : 0;
	}

	void TimingTrace::EndEncode(LONGLONG start, HRESULT result) noexcept
	{
		if (!ring_) return;
		const auto elapsed = (Counter() - start) * 10000000 / frequency_;
		maxEncodeTicks_ = (std::max)(maxEncodeTicks_, elapsed);
		if (elapsed >= 100000 || FAILED(result)) Log(FAILED(result) ? "error" : "encode", 0, elapsed);
	}
}
