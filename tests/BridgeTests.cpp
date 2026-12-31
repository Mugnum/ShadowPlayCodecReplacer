#define NOMINMAX
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mftransform.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <vector>

#include "../ShadowPlayAudioBridge/include/PacketClock.h"

using Microsoft::WRL::ComPtr;
using CreateEncoder = HRESULT(WINAPI*)(IUnknown*, REFIID, void**);
using ConfigureEncoder = HRESULT(WINAPI*)(UINT32);

static void Check(HRESULT hr)
{
	if (FAILED(hr))
	{
		std::fprintf(stderr, "Unexpected HRESULT 0x%08lx\n", hr);
		throw std::runtime_error("Media Foundation call failed");
	}
}

static void Require(bool value, const char* message)
{
	if (!value) throw std::runtime_error(message);
}

static constexpr LONGLONG Ticks(LONGLONG frames)
{
	return frames * 10000000 / 48000;
}

static ComPtr<IMFSample> Sample(DWORD size)
{
	ComPtr<IMFSample> sample;
	ComPtr<IMFMediaBuffer> buffer;
	Check(MFCreateSample(&sample));
	Check(MFCreateMemoryBuffer(size, &buffer));
	Check(sample->AddBuffer(buffer.Get()));
	return sample;
}

struct Packet
{
	LONGLONG time;
	LONGLONG duration;
	std::vector<BYTE> bytes;
};

class Stream
{
public:
	ComPtr<IMFTransform> encoder;
	std::vector<Packet> packets;
	LONGLONG frames = 0;
	DWORD capacity = 0;

	explicit Stream(CreateEncoder create)
	{
		// A plain sample cannot provide IMFTransform, so fallback must fail.
		auto original = Sample(4);
		Check(create(original.Get(), IID_PPV_ARGS(&encoder)));
		ComPtr<IMFMediaType> input, output;
		Check(encoder->GetInputAvailableType(0, 0, &input));
		Check(encoder->SetInputType(0, input.Get(), 0));
		Check(encoder->GetOutputAvailableType(0, 0, &output));
		Check(encoder->SetOutputType(0, output.Get(), 0));
		MFT_OUTPUT_STREAM_INFO info{};
		Check(encoder->GetOutputStreamInfo(0, &info));
		capacity = info.cbSize;
	}

	void Input(DWORD count, LONGLONG time, bool timed = true)
	{
		auto sample = Sample(count * 4);
		ComPtr<IMFMediaBuffer> buffer;
		Check(sample->GetBufferByIndex(0, &buffer));
		BYTE* data = nullptr;
		Check(buffer->Lock(&data, nullptr, nullptr));
		// Identical PCM for every chunking and clock, with an impulse at frame 5000.
		for (DWORD i = 0; i < count; ++i)
		{
			const auto index = frames + i;
			const short v = index == 5000 ? 30000 : static_cast<short>((index * 37) % 2048 - 1024);
			reinterpret_cast<short*>(data)[i * 2] = v;
			reinterpret_cast<short*>(data)[i * 2 + 1] = v;
		}
		Check(buffer->Unlock());
		Check(buffer->SetCurrentLength(count * 4));
		if (timed) Check(sample->SetSampleTime(time));
		Check(sample->SetSampleDuration(Ticks(count)));
		Check(encoder->ProcessInput(0, sample.Get(), 0));
		frames += count;
	}

	void Read()
	{
		for (unsigned i = 0; i < 1000; ++i)
		{
			auto sample = Sample(capacity);
			MFT_OUTPUT_DATA_BUFFER out{};
			out.pSample = sample.Get();
			DWORD status = 0;
			HRESULT hr = encoder->ProcessOutput(0, 1, &out, &status);
			if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) return;
			Check(hr);
			Packet packet{};
			Check(sample->GetSampleTime(&packet.time));
			Check(sample->GetSampleDuration(&packet.duration));
			ComPtr<IMFMediaBuffer> buffer;
			Check(sample->GetBufferByIndex(0, &buffer));
			BYTE* data = nullptr;
			DWORD size = 0;
			Check(buffer->Lock(&data, nullptr, &size));
			packet.bytes.assign(data, data + size);
			Check(buffer->Unlock());
			Require(size != 0, "Empty packet");
			packets.push_back(std::move(packet));
		}
		throw std::runtime_error("Output did not terminate");
	}

	void Drain()
	{
		Check(encoder->ProcessMessage(MFT_MESSAGE_COMMAND_DRAIN, 0));
		Read();
	}
};

static void CheckClock()
{
	ShadowPlayAudioBridge::PacketClock clock;
	constexpr LONGLONG anchor = 432100000000;
	constexpr int hours = 12;
	LONGLONG previous = 0;
	for (LONGLONG k = 0; k < hours * 3600LL * 48000 / 1024; ++k)
	{
		const auto position = Ticks(k * 1024);
		const auto source = anchor + position + position / 10000; // 100 ppm
		clock.Observe(source + (k % 3 - 1) * 50000, 0);
		const auto packet = clock.Next();
		Require(*packet.timestamp > previous, "Clock moved backwards");
		if (k > 300) Require(std::abs(*packet.timestamp - source) < 2000, "Clock drifted");
		previous = *packet.timestamp;
	}
	std::puts("12-hour clock simulation passed (100 ppm drift and 5 ms jitter)");

	clock = {};
	clock.Observe(anchor, 0);
	clock.Next();
	clock.Observe(anchor + Ticks(1024) + 10000000, 0);
	for (int k = 1; k <= 3; ++k)
		Require(clock.Next().timestamp == anchor + Ticks(k * 1024), "One late multi-packet input caused a jump");
	clock.Observe(anchor + Ticks(4096) + 10000000, 0);
	Require(clock.Next().timestamp == anchor + Ticks(4096) + 10000000, "Long capture gap lost");
}

static void CheckTimeline(const Stream& stream, LONGLONG start)
{
	Require(stream.packets.size() == static_cast<size_t>((stream.frames + 1023) / 1024), "Wrong packet count");
	for (size_t i = 0; i < stream.packets.size(); ++i)
	{
		const auto& packet = stream.packets[i];
		Require(packet.time == start + Ticks(i * 1024), "Timestamp mismatch");
		Require(packet.duration == Ticks((i + 1) * 1024) - Ticks(i * 1024), "Duration mismatch");
	}
}

static void Run(CreateEncoder create)
{
	constexpr LONGLONG start = 123456789012;
	Stream normal(create), irregular(create), jitter(create);
	for (int i = 0; i < 1200; ++i)
	{
		normal.Input(480, start + Ticks(normal.frames));
		normal.Read();
	}
	normal.Drain();
	CheckTimeline(normal, start);
	Require(normal.packets.size() == 563, "Partial packet lost");
	std::printf("12 s of 10 ms input blocks: %zu packets after drain\n", normal.packets.size());

	// Fragmentation and missing timestamps cannot change either samples or clock.
	for (DWORD size : { 1, 64, 959, 4097, 21, 7777 })
	{
		irregular.Input(size, start + Ticks(irregular.frames), irregular.frames == 0);
		irregular.Read();
	}
	while (irregular.frames < normal.frames)
	{
		irregular.Input(static_cast<DWORD>(std::min(6561LL, normal.frames - irregular.frames)), 0, false);
		irregular.Read();
	}
	irregular.Drain();
	CheckTimeline(irregular, start);

	// Model measured *packet* offsets at AAC boundaries. These are synthetic
	// tests, not assertions about the original NVIDIA callback sequence.
	for (int i = 0; jitter.frames < normal.frames; ++i)
	{
		LONGLONG offset = 0;
		if (i == 25) offset = 2000000; // single late timestamp
		if (i >= 75) offset += 952500;
		if (i >= 300) offset += 1599200;
		if (i >= 40) offset += (i % 30 < 15 ? 50000 : -50000);
		jitter.Input(static_cast<DWORD>(std::min(1024LL, normal.frames - jitter.frames)),
			start + Ticks(jitter.frames) + offset);
		jitter.Read();
	}
	jitter.Drain();
	Require(jitter.packets.size() == normal.packets.size(), "Packet count changed with jitter");
	LONGLONG peakError = 0;
	for (size_t i = 0; i < normal.packets.size(); ++i)
	{
		const auto& packet = jitter.packets[i];
		Require(normal.packets[i].bytes == irregular.packets[i].bytes, "Fragmentation changed AAC");
		Require(normal.packets[i].bytes == packet.bytes, "Clock correction changed AAC");
		if (i < 40) Require(packet.time == normal.packets[i].time, "Single spike leaked into output");
		if (i > 0)
		{
			const auto& last = jitter.packets[i-1];
			peakError = std::max(peakError, std::abs(packet.time - last.time - last.duration));
		}
	}
	Require(peakError <= 10000, "Too much packet jitter");
	Require(std::abs(jitter.packets.back().time - normal.packets.back().time - 2551700) < 50000,
		"Clock did not converge after two sustained steps");
	std::printf("Byte-identical AAC, max interval error %.3f ms\n", peakError / 10000.0);

	Stream stalled(create);
	for (int i = 0; i < 12; ++i)
	{
		stalled.Input(1024, start + Ticks(stalled.frames) + (i < 5 ? 0 : 10000000));
		stalled.Read();
	}
	stalled.Drain();
	Require(stalled.packets.size() == 12, "Stall changed the packet count");
	for (int i = 0; i < 12; ++i)
		Require(stalled.packets[i].time == start + Ticks(i * 1024) + (i < 5 ? 0 : 10000000),
			"Long gap attached to the wrong packet");

	// Reuse after completed drain, flush while data is pending, and retry
	// ProcessOutput after the host supplied too small a buffer.
	normal.packets.clear();
	normal.frames = 0;
	normal.Input(5, 0);
	Check(normal.encoder->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0));
	normal.frames = 0;
	normal.Input(4096, start);
	auto smallBuffer = Sample(8);
	MFT_OUTPUT_DATA_BUFFER out{};
	out.pSample = smallBuffer.Get();
	DWORD status = 0;
	Require(normal.encoder->ProcessOutput(0, 1, &out, &status) == MF_E_BUFFERTOOSMALL,
		"Expected output buffer retry");
	normal.Read();
	normal.Drain();
	CheckTimeline(normal, start);
	for (DWORD count : { 0, 1, 480, 1023, 1024, 1025, 2048, 4097 })
	{
		Stream tail(create);
		if (count) tail.Input(count, start);
		tail.Drain();
		CheckTimeline(tail, start);
	}
	std::puts("Drain, flush, stream reuse and small-buffer retry passed");
	CheckClock();
}

int wmain(int argc, wchar_t** argv)
{
	try
	{
		Require(argc == 2, "Specify the bridge DLL path");
		Check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
		Check(MFStartup(MF_VERSION));
		HMODULE bridge = LoadLibraryW(argv[1]);
		Require(bridge != nullptr, "Cannot load bridge");
		auto configure = reinterpret_cast<ConfigureEncoder>(GetProcAddress(bridge, "ConfigureReplacementAudioEncoder"));
		auto create = reinterpret_cast<CreateEncoder>(GetProcAddress(bridge, "CreateReplacementAudioEncoder"));
		Require(configure && create, "Bridge exports missing");
		Check(configure(384));
		Run(create);
		FreeLibrary(bridge);
		Check(MFShutdown());
		CoUninitialize();
		std::puts("Bridge tests passed");
		return 0;
	}
	catch (const std::exception& e)
	{
		std::fprintf(stderr, "%s\n", e.what());
		return 1;
	}
}
