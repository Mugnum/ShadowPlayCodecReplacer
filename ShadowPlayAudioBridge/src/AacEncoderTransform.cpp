#include "AacEncoderTransform.h"
#include "AudioFormat.h"
#include "CodecSettings.h"

#include <algorithm>
#include <cstring>
#include <new>
#include <utility>

#include <mferror.h>

namespace ShadowPlayAudioBridge
{
	HRESULT AacEncoderTransform::Create(REFIID requestedInterface, void** result)
	{
		if (!result)
		{
			return E_POINTER;
		}

		*result = nullptr;

		auto* transform = new (std::nothrow) AacEncoderTransform();

		if (!transform)
		{
			return E_OUTOFMEMORY;
		}

		HRESULT hr = transform->encoder_.Initialize();

		if (SUCCEEDED(hr))
		{
			hr = transform->QueryInterface(
				requestedInterface,
				result);
		}

		transform->Release();

		return hr;
	}

	AacEncoderTransform::~AacEncoderTransform()
	{
		if (inputType_)
		{
			inputType_->Release();
		}

		if (outputType_)
		{
			outputType_->Release();
		}
	}

	HRESULT AacEncoderTransform::QueryInterface(REFIID riid, void** result)
	{
		if (!result)
		{
			return E_POINTER;
		}

		*result = nullptr;

		if (riid == IID_IUnknown ||
			riid == __uuidof(IMFTransform))
		{
			*result = static_cast<IMFTransform*>(this);
			AddRef();
			return S_OK;
		}

		return E_NOINTERFACE;
	}

	ULONG AacEncoderTransform::AddRef()
	{
		return static_cast<ULONG>(
			InterlockedIncrement(&referenceCount_));
	}

	ULONG AacEncoderTransform::Release()
	{
		ULONG count = static_cast<ULONG>(
			InterlockedDecrement(&referenceCount_));

		if (count == 0)
		{
			delete this;
		}

		return count;
	}

	HRESULT AacEncoderTransform::GetStreamLimits(DWORD* inputMinimum,
		DWORD* inputMaximum, DWORD* outputMinimum, DWORD* outputMaximum)
	{
		if (!inputMinimum || !inputMaximum ||
			!outputMinimum || !outputMaximum)
		{
			return E_POINTER;
		}

		*inputMinimum = 1;
		*inputMaximum = 1;
		*outputMinimum = 1;
		*outputMaximum = 1;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetStreamCount(DWORD* inputStreams, DWORD* outputStreams)
	{
		if (!inputStreams || !outputStreams)
		{
			return E_POINTER;
		}

		*inputStreams = 1;
		*outputStreams = 1;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetStreamIDs(DWORD, DWORD*, DWORD, DWORD*)
	{
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::GetInputStreamInfo(DWORD streamId,
		MFT_INPUT_STREAM_INFO* streamInfo)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!streamInfo)
		{
			return E_POINTER;
		}

		ZeroMemory(streamInfo, sizeof(*streamInfo));

		streamInfo->cbSize = 1920;
		streamInfo->cbAlignment = 1;
		streamInfo->dwFlags = MFT_INPUT_STREAM_WHOLE_SAMPLES;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetOutputStreamInfo(DWORD streamId,
		MFT_OUTPUT_STREAM_INFO* streamInfo)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!streamInfo)
		{
			return E_POINTER;
		}

		ZeroMemory(streamInfo, sizeof(*streamInfo));

		streamInfo->cbSize = static_cast<DWORD>(
			Settings::kEncodedPacketBufferBytes);

		streamInfo->cbAlignment = 1;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetAttributes(IMFAttributes** attributes)
	{
		if (!attributes)
		{
			return E_POINTER;
		}

		*attributes = nullptr;
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::GetInputStreamAttributes(DWORD, IMFAttributes** attributes)
	{
		if (!attributes)
		{
			return E_POINTER;
		}

		*attributes = nullptr;
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::GetOutputStreamAttributes(DWORD, IMFAttributes** attributes)
	{
		if (!attributes)
		{
			return E_POINTER;
		}

		*attributes = nullptr;
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::DeleteInputStream(DWORD)
	{
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::AddInputStreams(DWORD, DWORD*)
	{
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::GetInputAvailableType(DWORD streamId,
		DWORD typeIndex, IMFMediaType** mediaType)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (typeIndex != 0)
		{
			return MF_E_NO_MORE_TYPES;
		}

		return CreatePcmInputType(mediaType);
	}

	HRESULT AacEncoderTransform::GetOutputAvailableType(DWORD streamId,
		DWORD typeIndex, IMFMediaType** mediaType)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (typeIndex != 0)
		{
			return MF_E_NO_MORE_TYPES;
		}

		return CreateAacOutputType(mediaType);
	}

	HRESULT AacEncoderTransform::SetInputType(DWORD streamId,
		IMFMediaType* mediaType, DWORD flags)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!mediaType)
		{
			if ((flags & MFT_SET_TYPE_TEST_ONLY) != 0)
			{
				return S_OK;
			}

			if (inputType_)
			{
				inputType_->Release();
				inputType_ = nullptr;
			}

			encoder_.Reset();
			ResetStreamState();

			return S_OK;
		}

		HRESULT hr = ValidatePcmInputType(mediaType);

		if (FAILED(hr))
		{
			return hr;
		}

		if ((flags & MFT_SET_TYPE_TEST_ONLY) != 0)
		{
			return S_OK;
		}

		// Clearing the input type closes FDK even if the output type remains set.
		if (!inputType_ && outputType_)
		{
			hr = ResetEncoderForNewStream();
			if (FAILED(hr)) return hr;
		}

		mediaType->AddRef();

		if (inputType_)
		{
			inputType_->Release();
		}

		inputType_ = mediaType;

		return S_OK;
	}

	HRESULT AacEncoderTransform::SetOutputType(DWORD streamId,
		IMFMediaType* mediaType, DWORD flags)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!mediaType)
		{
			if ((flags & MFT_SET_TYPE_TEST_ONLY) != 0)
			{
				return S_OK;
			}

			encoder_.Reset();
			ResetStreamState();

			if (outputType_)
			{
				outputType_->Release();
				outputType_ = nullptr;
			}

			return S_OK;
		}

		if ((flags & MFT_SET_TYPE_TEST_ONLY) != 0)
		{
			return ValidateAacOutputType(mediaType);
		}

		IMFMediaType* configuredType = nullptr;
		HRESULT hr = CreateConfiguredAacOutputType(
			mediaType,
			&configuredType);

		if (FAILED(hr))
		{
			return hr;
		}

		encoder_.Reset();
		hr = encoder_.Initialize();

		if (FAILED(hr))
		{
			configuredType->Release();
			return hr;
		}

		ResetStreamState();

		if (outputType_)
		{
			outputType_->Release();
		}

		outputType_ = configuredType;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetInputCurrentType(DWORD streamId, IMFMediaType** mediaType)
	{
		if (!mediaType)
		{
			return E_POINTER;
		}

		*mediaType = nullptr;

		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!inputType_)
		{
			return MF_E_TRANSFORM_TYPE_NOT_SET;
		}

		inputType_->AddRef();
		*mediaType = inputType_;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetOutputCurrentType(DWORD streamId, IMFMediaType** mediaType)
	{
		if (!mediaType)
		{
			return E_POINTER;
		}

		*mediaType = nullptr;

		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!outputType_)
		{
			return MF_E_TRANSFORM_TYPE_NOT_SET;
		}

		outputType_->AddRef();
		*mediaType = outputType_;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetInputStatus(DWORD streamId, DWORD* flags)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!flags)
		{
			return E_POINTER;
		}

		bool canAcceptInput = !outputPacket_ &&
			(!isDraining_ || encoderDrainComplete_);

		*flags = canAcceptInput
			? MFT_INPUT_STATUS_ACCEPT_DATA
			: 0;

		return S_OK;
	}

	HRESULT AacEncoderTransform::GetOutputStatus(DWORD* flags)
	{
		if (!flags)
		{
			return E_POINTER;
		}

		bool canProduceOutput = outputPacket_.has_value() ||
			(isDraining_ && !encoderDrainComplete_);

		*flags = canProduceOutput
			? MFT_OUTPUT_STATUS_SAMPLE_READY
			: 0;

		return S_OK;
	}

	HRESULT AacEncoderTransform::SetOutputBounds(LONGLONG, LONGLONG)
	{
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::ProcessEvent(DWORD, IMFMediaEvent*)
	{
		return E_NOTIMPL;
	}

	HRESULT AacEncoderTransform::ProcessMessage(MFT_MESSAGE_TYPE message, ULONG_PTR)
	{
		switch (message)
		{
		case MFT_MESSAGE_COMMAND_FLUSH:
			return ResetEncoderForNewStream();

		case MFT_MESSAGE_NOTIFY_END_OF_STREAM:
			return S_OK;

		case MFT_MESSAGE_COMMAND_DRAIN:
			isDraining_ = true;
			encoderDrainComplete_ = false;
			return S_OK;

		case MFT_MESSAGE_NOTIFY_END_STREAMING:
			return ResetEncoderForNewStream();

		default:
			return S_OK;
		}
	}

	HRESULT AacEncoderTransform::ProcessInput(DWORD streamId, IMFSample* sample, DWORD flags)
	{
		if (streamId != 0)
		{
			return MF_E_INVALIDSTREAMNUMBER;
		}

		if (!sample || flags != 0)
		{
			return E_INVALIDARG;
		}

		if (!inputType_ || !outputType_)
		{
			return MF_E_TRANSFORM_TYPE_NOT_SET;
		}

		if (isDraining_)
		{
			if (!encoderDrainComplete_)
			{
				return MF_E_NOTACCEPTING;
			}

			HRESULT resetResult = ResetEncoderForNewStream();

			if (FAILED(resetResult))
			{
				return resetResult;
			}
		}

		if (outputPacket_.has_value())
		{
			return MF_E_NOTACCEPTING;
		}

		IMFMediaBuffer* mediaBuffer = nullptr;
		HRESULT hr = sample->ConvertToContiguousBuffer(&mediaBuffer);

		if (FAILED(hr))
		{
			return hr;
		}

		BYTE* data = nullptr;
		DWORD maximumLength = 0;
		DWORD currentLength = 0;
		hr = mediaBuffer->Lock(&data, &maximumLength, &currentLength);

		if (FAILED(hr))
		{
			mediaBuffer->Release();
			return hr;
		}

		if ((currentLength % Settings::kBlockAlignment) != 0)
		{
			mediaBuffer->Unlock();
			mediaBuffer->Release();

			return E_INVALIDARG;
		}

		const std::uint32_t frameCount = currentLength / Settings::kBlockAlignment;

		if (currentLength != 0)
		{
			pcmBuffer_.insert(pcmBuffer_.end(), data, data + currentLength);
		}
		mediaBuffer->Unlock();
		mediaBuffer->Release();

		LONGLONG inputTimestamp = 0;
		const bool timed = SUCCEEDED(sample->GetSampleTime(&inputTimestamp));
		trace_.Input(frameCount, timed, inputTimestamp);

		// Timestamp each AAC unit once, at its first PCM frame. FDK can return
		// that unit several callbacks later, including during drain.
		if (timed && frameCount)
		{
			const auto gap = clock_.Observe(inputTimestamp, nextPacketOffset_);
			if (gap)
			{
				// The first affected block can still be in FDK's lookahead.
				// Keep the gap on that block, not one AAC unit later.
				const auto count = (std::min)(packetsSinceObservation_, pendingPacketTimings_.size());
				for (std::size_t i = 0; i < count; ++i)
				{
					auto& time = pendingPacketTimings_[pendingPacketTimings_.size() - 1 - i].timestamp;
					if (time) *time += gap;
				}
			}
			packetsSinceObservation_ = 0;
		}
		while (nextPacketOffset_ < frameCount)
		{
			pendingPacketTimings_.push_back(clock_.Next());
			++packetsSinceObservation_;
			nextPacketOffset_ += Settings::kAacSamplesPerAccessUnit;
		}
		nextPacketOffset_ -= frameCount;

		return EncodeBufferedPcm();
	}

	HRESULT AacEncoderTransform::ProcessOutput(DWORD flags,
		DWORD outputBufferCount, MFT_OUTPUT_DATA_BUFFER* outputBuffers, DWORD* status)
	{
		if (flags != 0)
		{
			return E_INVALIDARG;
		}

		if (!outputBuffers || outputBufferCount != 1)
		{
			return E_INVALIDARG;
		}

		if (status)
		{
			*status = 0;
		}

		HRESULT hr = PumpAvailableOutput();

		if (FAILED(hr))
		{
			return hr;
		}

		if (!outputPacket_)
		{
			return MF_E_TRANSFORM_NEED_MORE_INPUT;
		}

		IMFSample* sample = outputBuffers[0].pSample;

		if (!sample)
		{
			return E_INVALIDARG;
		}

		const EncodedAudioPacket& packet = *outputPacket_;

		IMFMediaBuffer* mediaBuffer = nullptr;

		hr = sample->ConvertToContiguousBuffer(&mediaBuffer);

		if (FAILED(hr))
		{
			return hr;
		}

		BYTE* destination = nullptr;
		DWORD maximumLength = 0;
		DWORD currentLength = 0;
		hr = mediaBuffer->Lock(&destination, &maximumLength, &currentLength);

		if (FAILED(hr))
		{
			mediaBuffer->Release();
			return hr;
		}

		if (maximumLength < packet.payload.size())
		{
			mediaBuffer->Unlock();
			mediaBuffer->Release();
			return MF_E_BUFFERTOOSMALL;
		}

		std::memcpy(destination, packet.payload.data(), packet.payload.size());
		hr = mediaBuffer->SetCurrentLength(static_cast<DWORD>(packet.payload.size()));

		mediaBuffer->Unlock();
		mediaBuffer->Release();

		if (FAILED(hr))
		{
			return hr;
		}

		if (packet.timing.timestamp)
		{
			hr = sample->SetSampleTime(*packet.timing.timestamp);
			if (FAILED(hr)) return hr;
		}
		hr = sample->SetSampleDuration(packet.timing.duration);
		if (FAILED(hr)) return hr;

		trace_.Output(packet.timing);
		outputPacket_.reset();

		// Try to expose another already-available AAC frame immediately.
		hr = PumpAvailableOutput();

		if (FAILED(hr))
		{
			return hr;
		}

		outputBuffers[0].dwStatus = !outputPacket_
			? 0
			: MFT_OUTPUT_DATA_BUFFER_INCOMPLETE;

		return S_OK;
	}

	HRESULT AacEncoderTransform::EncodeBufferedPcm()
	{
		constexpr std::size_t unitBytes = Settings::kAacSamplesPerAccessUnit * Settings::kBlockAlignment;
		while (pcmOffset_ < pcmBuffer_.size() && !outputPacket_)
		{
			const auto available = pcmBuffer_.size() - pcmOffset_;
			// Batch small capture callbacks. Only drain needs to submit a
			// partial final frame. Compact the unconsumed tail at most once.
			if (available < unitBytes && !isDraining_) break;

			FdkEncodeResult encoded{};
			const auto bytes = (std::min)(available, unitBytes);
			const auto start = trace_.StartEncode();
			HRESULT hr = encoder_.Encode(pcmBuffer_.data() + pcmOffset_, bytes, encoded);
			trace_.EndEncode(start, hr);
			if (FAILED(hr)) return hr;

			if (encoded.consumedInputBytes > bytes ||
				encoded.consumedInputBytes % Settings::kBlockAlignment != 0 ||
				(!encoded.consumedInputBytes && encoded.payload.empty()))
			{
				return E_FAIL;
			}
			pcmOffset_ += encoded.consumedInputBytes;
			if (!encoded.payload.empty())
			{
				hr = QueueEncodedPacket(std::move(encoded.payload));
				if (FAILED(hr)) return hr;
			}
		}

		if (pcmOffset_ && pcmBuffer_.size() - pcmOffset_ < unitBytes)
		{
			pcmBuffer_.erase(pcmBuffer_.begin(), pcmBuffer_.begin() + pcmOffset_);
			pcmOffset_ = 0;
		}
		return S_OK;
	}

	HRESULT AacEncoderTransform::PumpAvailableOutput()
	{
		if (outputPacket_.has_value())
		{
			return S_OK;
		}

		HRESULT hr = EncodeBufferedPcm();

		if (FAILED(hr))
		{
			return hr;
		}

		if (outputPacket_.has_value() || !isDraining_)
		{
			return S_OK;
		}

		if (!pcmBuffer_.empty())
		{
			return E_FAIL;
		}

		return DrainEncoder();
	}

	HRESULT AacEncoderTransform::DrainEncoder()
	{
		while (!encoderDrainComplete_ && !outputPacket_)
		{
			FdkEncodeResult drained = {};
			HRESULT hr = encoder_.Drain(drained);

			if (FAILED(hr))
			{
				return hr;
			}

			if (!drained.payload.empty())
			{
				hr = QueueEncodedPacket(std::move(drained.payload));
				if (FAILED(hr)) return hr;
			}

			if (drained.endOfStream)
			{
				encoderDrainComplete_ = true;
				return S_OK;
			}
		}

		return S_OK;
	}

	HRESULT AacEncoderTransform::QueueEncodedPacket(std::vector<std::uint8_t>&& payload)
	{
		if (primingPackets_ != 0)
		{
			--primingPackets_;
			return S_OK;
		}

		if (pendingPacketTimings_.empty()) return E_UNEXPECTED;

		outputPacket_ = EncodedAudioPacket{ std::move(payload), pendingPacketTimings_.front() };
		pendingPacketTimings_.pop_front();
		return S_OK;
	}

	HRESULT AacEncoderTransform::ResetEncoderForNewStream()
	{
		encoder_.Reset();
		HRESULT hr = encoder_.Initialize();
		ResetStreamState();
		return hr;
	}

	void AacEncoderTransform::ResetStreamState()
	{
		trace_.Reset();
		pcmBuffer_.clear();
		pcmOffset_ = 0;
		nextPacketOffset_ = 0;
		packetsSinceObservation_ = 0;
		primingPackets_ = encoder_.PrimingPackets();
		clock_ = {};
		pendingPacketTimings_.clear();
		outputPacket_.reset();
		isDraining_ = false;
		encoderDrainComplete_ = false;
	}
}
