/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#ifndef netwerk_naivefox_TransportCodec_h
#define netwerk_naivefox_TransportCodec_h

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace mozilla::naivefox::wire {

inline constexpr size_t kCellHeader = 16;
inline constexpr size_t kFrameHeader = 16;
inline constexpr size_t kMaxCell = 256 * 1024;
inline constexpr size_t kPacketMaxCell = 65344;
inline constexpr size_t kPacketMaxData =
    kPacketMaxCell - kCellHeader - kFrameHeader;
inline constexpr size_t kPacketPadThreshold = 8192;
inline constexpr size_t kMaxFrames = 4096;
inline constexpr size_t kMaxStreams = 32;
inline constexpr uint32_t kReceiveWindow = 512 * 1024;
inline constexpr uint32_t kHttp3ReceiveWindow = 1024 * 1024;
// Packet delivery receives with a larger window than the server's 1-MiB
// upload buffer.
inline constexpr uint32_t kPacketReceiveWindow = 4 * 1024 * 1024;
inline constexpr uint32_t kPacketSendWindow = kHttp3ReceiveWindow;
inline constexpr uint32_t kPacketCreditThreshold = kPacketReceiveWindow / 4;

enum class Kind : uint8_t {
  Open = 1,
  Data,
  Fin,
  Reset,
  Credit,
  Auth,
  Opened,
  Ack,
  Hello,
};

inline constexpr size_t ReadyRealtimeUpCapacity(size_t aBytes, bool aOpening) {
  return aBytes >= 64 * 1024  ? 128 * 1024
         : aBytes >= 8 * 1024 ? 16 * 1024
         : aBytes || aOpening ? 4 * 1024
                              : 512;
}

inline constexpr bool ValidRealtimeUpCapacity(size_t aCapacity) {
  return aCapacity == 512 || aCapacity == 4 * 1024 || aCapacity == 16 * 1024 ||
         aCapacity == 128 * 1024;
}

inline constexpr bool ValidRealtimeDownCapacity(size_t aCapacity) {
  return aCapacity == 512 || aCapacity == 8 * 1024 || aCapacity == 64 * 1024 ||
         aCapacity == 256 * 1024;
}

class CellStreamDecoder final {
 public:
  explicit CellStreamDecoder(bool aPacket = false) : mPacket(aPacket) {}
  bool Feed(const uint8_t* aData, size_t aLength,
            const std::function<bool(const std::vector<uint8_t>&)>& aCell);
  bool Empty() const { return mPrefixBytes == 0 && mBody.empty(); }

 private:
  const bool mPacket;
  uint32_t mLength = 0;
  size_t mPrefixBytes = 0;
  std::vector<uint8_t> mBody;
};

class UploadBuffer final {
 public:
  bool Append(const uint8_t* aData, size_t aLength);
  bool Consume(size_t aLength);
  bool CopyTo(uint8_t* aData, size_t aLength) const;
  size_t Size() const { return mLength; }
  bool Empty() const { return !mLength; }
  const uint8_t* Data() const {
    return mBytes.empty() ? nullptr : mBytes.data() + mHead;
  }
  size_t ContiguousSize() const;
  void Clear();

 private:
  std::vector<uint8_t> mBytes;
  size_t mHead = 0;
  size_t mLength = 0;
};

struct Frame {
  Kind kind = Kind::Data;
  uint32_t stream = 0;
  uint32_t sequence = 0;
  std::vector<uint8_t> body;

  size_t Size() const { return kFrameHeader + body.size(); }
};

// Output arguments remain unchanged on failure. Decode requires the complete
// HTTP body or WebSocket message, including filler, with its granted capacity.
bool Encode(uint32_t aSequence, size_t aCapacity,
            const std::vector<Frame>& aFrames, std::vector<uint8_t>& aOutput);
bool EncodePrefixed(uint32_t aSequence, size_t aCapacity,
                    const std::vector<Frame>& aFrames,
                    std::vector<uint8_t>& aOutput);
size_t PacketPaddedCapacity(size_t aUsed);
bool Decode(uint32_t aExpectedSequence, size_t aExpectedCapacity,
            const std::vector<uint8_t>& aInput, std::vector<Frame>& aFrames);

// Client-side state with bounded delivery credit. The owner serializes
// access and reserves queue space before creating a frame. Credit is returned
// only for bytes delivered to the local consumer.
class StreamState final {
 public:
  explicit StreamState(uint32_t aId, bool aHttp3 = false, bool aPacket = false)
      : mId(aId),
        mPacket(aPacket),
        mWindow(aPacket  ? kPacketReceiveWindow
                : aHttp3 ? kHttp3ReceiveWindow
                         : kReceiveWindow),
        mSendWindow(aPacket ? kPacketSendWindow : mWindow),
        mSendCredit(mSendWindow),
        mReceiveCredit(mWindow),
        mFailed(aId == 0) {}

  bool Receive(const Frame& aFrame);
  bool MakeData(const uint8_t* aData, size_t aLength, Frame& aFrame);
  bool MakeFin(Frame& aFrame);
  bool MakeReset(Frame& aFrame);
  bool Delivered(uint32_t aBytes);
  bool TakeCredit(Frame& aFrame);

  uint32_t Id() const { return mId; }
  bool IsOpened() const { return mOpened; }
  bool IsReset() const { return mReset || mFailed; }
  bool SentFin() const { return mSentFin; }
  bool ReceivedFin() const { return mReceivedFin; }
  uint32_t SendCredit() const { return mSendCredit; }
  uint32_t ReceiveCredit() const { return mReceiveCredit; }
  uint32_t PendingCredit() const { return mPendingCredit; }
  bool NeedsCreditWake() const {
    return mPacket ? mPendingCredit >= kPacketCreditThreshold
                   : mPendingCredit > 0;
  }
  uint32_t SendSequence() const { return mNextSend; }
  uint32_t ReceiveSequence() const { return mNextReceive; }
  uint32_t BufferedBytes() const { return mBufferedBytes; }
  bool IsDrained() const;

 private:
  bool Fail();

  const uint32_t mId;
  const bool mPacket;
  const uint32_t mWindow;
  const uint32_t mSendWindow;
  uint32_t mSendCredit;
  uint32_t mReceiveCredit;
  uint32_t mPendingCredit = 0;
  uint32_t mBufferedBytes = 0;
  uint32_t mNextSend = 0;
  uint32_t mNextReceive = 0;
  bool mOpened = false;
  bool mReset = false;
  bool mFailed = false;
  bool mSentFin = false;
  bool mReceivedFin = false;
};

}  // namespace mozilla::naivefox::wire

#endif  // netwerk_naivefox_TransportCodec_h
