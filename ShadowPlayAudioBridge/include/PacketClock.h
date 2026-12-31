#pragma once

#include "CodecSettings.h"

#include <algorithm>
#include <array>
#include <optional>

namespace ShadowPlayAudioBridge
{
	struct PacketTiming
	{
		std::optional<LONGLONG> timestamp;
		LONGLONG duration;
	};

	// Project timestamps from the input sample clock onto AAC frame boundaries.
	// No PCM is thrown away, repeated or synthesized to correct a timestamp.
	class PacketClock
	{
	public:
		static constexpr LONGLONG Ticks(LONGLONG frames) noexcept
		{
			return frames * 10000000 / Settings::kSampleRate;
		}

		// Observe once per PCM buffer, even when it spans zero or several
		// AAC boundaries. One delayed input must count as only one observation.
		// Return a confirmed long gap so the caller can place it at the
		// first affected packet if it is still buffered by the encoder.
		LONGLONG Observe(LONGLONG timestamp, UINT framesUntilNextPacket) noexcept
		{
			const auto observedOrigin = timestamp - Ticks(frames_ - framesUntilNextPacket);
			if (!origin_)
			{
				origin_ = target_ = observedOrigin;
				history_.fill(observedOrigin);
				return 0;
			}

			std::array<LONGLONG, 3> recent{ history_[0], history_[1], observedOrigin };
			const auto previous = history_[1];
			history_ = { history_[1], observedOrigin };
			std::sort(recent.begin(), recent.end());
			target_ = recent[1];

			// Preserve long outages after two consecutive observations.
			// Slewing a one-second capture gap would take over 20 seconds.
			constexpr LONGLONG outage = 250 * kMillisecond;
			if (previous - *origin_ > outage && observedOrigin - *origin_ > outage)
			{
				const auto gap = target_ - *origin_;
				origin_ = target_;
				return gap;
			}
			return 0;
		}

		PacketTiming Next() noexcept
		{
			const auto position = Ticks(frames_);
			frames_ += Settings::kAacSamplesPerAccessUnit;
			const auto duration = Ticks(frames_) - position;
			if (!origin_) return { std::nullopt, duration };

			// Follow slow hardware clock drift without passing through the
			// 5-10 ms jitter of individual capture buffers. Slew by at most
			// 1 ms per packet.
			const auto error = target_ - *origin_;
			*origin_ += std::clamp(error / 32, -kMillisecond, kMillisecond);

			return { *origin_ + position, duration };
		}

	private:
		static constexpr LONGLONG kMillisecond = 10000;
		LONGLONG frames_ = 0;
		LONGLONG target_ = 0;
		std::optional<LONGLONG> origin_;
		std::array<LONGLONG, 2> history_{};
	};
}
