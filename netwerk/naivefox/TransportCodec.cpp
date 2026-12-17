/* This Source Code Form is subject to the terms of the Mozilla Public
 * License, v. 2.0. If a copy of the MPL was not distributed with this
 * file, You can obtain one at http://mozilla.org/MPL/2.0/. */

#include "TransportCodec.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "pk11pub.h"

namespace mozilla::naivefox::wire {
bool CellStreamDecoder::Feed(
    const uint8_t* aData, size_t aLength,
    const std::function<bool(const std::vector<uint8_t>&)>& aCell) {
  while (aLength) {
    while (mPrefixBytes < 4 && aLength) {
      mLength = (mLength << 8) | *aData++;
      ++mPrefixBytes;
      --aLength;
    }
    if (mPrefixBytes < 4) {
      return true;
    }
    if (mPacket ? (mLength < kCellHeader || mLength > kPacketMaxCell)
                : !ValidRealtimeDownCapacity(mLength)) {
      return false;
    }
    const size_t count = std::min(aLength, size_t(mLength) - mBody.size());
    mBody.insert(mBody.end(), aData, aData + count);
    aData += count;
    aLength -= count;
    if (mBody.size() == mLength) {
      if (!aCell(mBody)) {
        return false;
      }
      mBody.clear();
      mLength = 0;
      mPrefixBytes = 0;
    }
  }
  return true;
}

namespace {

uint32_t ReadUint32(const uint8_t* aBytes) {
  return (uint32_t(aBytes[0]) << 24) | (uint32_t(aBytes[1]) << 16) |
         (uint32_t(aBytes[2]) << 8) | uint32_t(aBytes[3]);
}

void WriteUint32(uint8_t* aBytes, uint32_t aValue) {
  aBytes[0] = static_cast<uint8_t>(aValue >> 24);
  aBytes[1] = static_cast<uint8_t>(aValue >> 16);
  aBytes[2] = static_cast<uint8_t>(aValue >> 8);
  aBytes[3] = static_cast<uint8_t>(aValue);
}

bool ValidKind(Kind aKind) {
  return aKind >= Kind::Open && aKind <= Kind::Hello;
}

}  // namespace

bool UploadBuffer::Append(const uint8_t* aData, size_t aLength) {
  if (aLength > kMaxCell - mLength || (aLength && !aData)) {
    return false;
  }
  if (!aLength) {
    return true;
  }
  if (mBytes.empty()) {
    mBytes.resize(kMaxCell);
  }
  const size_t tail = (mHead + mLength) % kMaxCell;
  const size_t first = std::min(aLength, kMaxCell - tail);
  std::memcpy(mBytes.data() + tail, aData, first);
  std::memcpy(mBytes.data(), aData + first, aLength - first);
  mLength += aLength;
  return true;
}

bool UploadBuffer::Consume(size_t aLength) {
  if (aLength > mLength) {
    return false;
  }
  mLength -= aLength;
  mHead = mLength ? (mHead + aLength) % kMaxCell : 0;
  return true;
}

size_t UploadBuffer::ContiguousSize() const {
  return std::min(mLength, kMaxCell - mHead);
}

void UploadBuffer::Clear() {
  mBytes.clear();
  mHead = mLength = 0;
}

bool UploadBuffer::CopyTo(uint8_t* aData, size_t aLength) const {
  if (aLength > mLength || (aLength && !aData)) {
    return false;
  }
  if (!aLength) {
    return true;
  }
  const size_t first = std::min(aLength, ContiguousSize());
  std::memcpy(aData, Data(), first);
  std::memcpy(aData + first, mBytes.data(), aLength - first);
  return true;
}

namespace {

bool EncodeAt(uint32_t aSequence, size_t aCapacity,
              const std::vector<Frame>& aFrames, size_t aPrefix,
              std::vector<uint8_t>& aOutput) {
  if (aCapacity < kCellHeader || aCapacity > kMaxCell ||
      aFrames.size() > kMaxFrames) {
    return false;
  }
  size_t used = kCellHeader;
  for (const Frame& frame : aFrames) {
    if (!ValidKind(frame.kind) || aCapacity - used < kFrameHeader ||
        frame.body.size() > aCapacity - used - kFrameHeader) {
      return false;
    }
    used += frame.Size();
  }

  std::vector<uint8_t> output(aPrefix + aCapacity);
  uint8_t* cell = output.data() + aPrefix;
  // NSS limits one DRBG request to 65536 bytes.
  for (size_t offset = used; offset < aCapacity;) {
    const size_t length = std::min(aCapacity - offset, size_t{65536});
    if (PK11_GenerateRandom(cell + offset, static_cast<int>(length)) !=
        SECSuccess) {
      return false;
    }
    offset += length;
  }
  std::memcpy(cell, "NFOX", 4);
  WriteUint32(cell + 4, aSequence);
  WriteUint32(cell + 8, static_cast<uint32_t>(used));
  cell[12] = static_cast<uint8_t>(aFrames.size() >> 8);
  cell[13] = static_cast<uint8_t>(aFrames.size());
  size_t pos = kCellHeader;
  for (const Frame& frame : aFrames) {
    cell[pos] = static_cast<uint8_t>(frame.kind);
    WriteUint32(cell + pos + 4, frame.stream);
    WriteUint32(cell + pos + 8, frame.sequence);
    WriteUint32(cell + pos + 12, static_cast<uint32_t>(frame.body.size()));
    if (!frame.body.empty()) {
      std::memcpy(cell + pos + kFrameHeader, frame.body.data(),
                  frame.body.size());
    }
    pos += frame.Size();
  }
  aOutput = std::move(output);
  return true;
}

}  // namespace

bool Encode(uint32_t aSequence, size_t aCapacity,
            const std::vector<Frame>& aFrames, std::vector<uint8_t>& aOutput) {
  return EncodeAt(aSequence, aCapacity, aFrames, 0, aOutput);
}

bool EncodePrefixed(uint32_t aSequence, size_t aCapacity,
                    const std::vector<Frame>& aFrames,
                    std::vector<uint8_t>& aOutput) {
  if (!EncodeAt(aSequence, aCapacity, aFrames, 4, aOutput)) {
    return false;
  }
  WriteUint32(aOutput.data(), static_cast<uint32_t>(aCapacity));
  return true;
}

size_t PacketPaddedCapacity(size_t aUsed) {
  if (aUsed >= kPacketPadThreshold || aUsed >= kPacketMaxCell) {
    return aUsed;
  }
  uint8_t raw[2] = {0, 0};
  if (PK11_GenerateRandom(raw, sizeof(raw)) != SECSuccess) {
    return aUsed;
  }
  const size_t r = (size_t(raw[0]) << 8) | raw[1];
  const size_t pad = aUsed < 512 ? (32 + (r % 385)) : (64 + (r % 513));
  return std::min(aUsed + pad, kPacketMaxCell);
}

bool Decode(uint32_t aExpectedSequence, size_t aExpectedCapacity,
            const std::vector<uint8_t>& aInput, std::vector<Frame>& aFrames) {
  if (aExpectedCapacity < kCellHeader || aExpectedCapacity > kMaxCell ||
      aInput.size() != aExpectedCapacity ||
      std::memcmp(aInput.data(), "NFOX", 4) != 0 ||
      ReadUint32(aInput.data() + 4) != aExpectedSequence || aInput[15] != 0 ||
      aInput[14] != 0) {
    return false;
  }
  const size_t used = ReadUint32(aInput.data() + 8);
  const size_t count = (size_t(aInput[12]) << 8) | aInput[13];
  if (used < kCellHeader || used > aInput.size() || count > kMaxFrames ||
      count > (used - kCellHeader) / kFrameHeader) {
    return false;
  }

  size_t pos = kCellHeader;
  for (size_t i = 0; i < count; ++i) {
    if (used - pos < kFrameHeader) {
      return false;
    }
    const uint8_t* header = aInput.data() + pos;
    const size_t length = ReadUint32(header + 12);
    if (!ValidKind(static_cast<Kind>(header[0])) || header[1] != 0 ||
        header[2] != 0 || header[3] != 0 ||
        length > used - pos - kFrameHeader) {
      return false;
    }
    pos += kFrameHeader + length;
  }
  if (pos != used) {
    return false;
  }

  std::vector<Frame> frames;
  frames.reserve(count);
  pos = kCellHeader;
  for (size_t i = 0; i < count; ++i) {
    const uint8_t* header = aInput.data() + pos;
    const size_t length = ReadUint32(header + 12);
    frames.push_back({static_cast<Kind>(header[0]), ReadUint32(header + 4),
                      ReadUint32(header + 8),
                      std::vector<uint8_t>(header + kFrameHeader,
                                           header + kFrameHeader + length)});
    pos += kFrameHeader + length;
  }
  aFrames = std::move(frames);
  return true;
}

bool StreamState::Fail() {
  mFailed = true;
  return false;
}

bool StreamState::Receive(const Frame& aFrame) {
  if (IsReset() || aFrame.stream != mId) {
    return Fail();
  }
  switch (aFrame.kind) {
    case Kind::Opened:
      if (mOpened || aFrame.sequence != 0 || !aFrame.body.empty()) {
        return Fail();
      }
      mOpened = true;
      return true;
    case Kind::Data:
      if (!mOpened || mReceivedFin || aFrame.sequence != mNextReceive ||
          aFrame.body.empty() ||
          aFrame.body.size() > kMaxCell - kCellHeader - kFrameHeader ||
          aFrame.body.size() > mReceiveCredit) {
        return Fail();
      }
      // Byte offsets wrap modulo 2^32; outstanding data remains credit-bound.
      mNextReceive += static_cast<uint32_t>(aFrame.body.size());
      mReceiveCredit -= static_cast<uint32_t>(aFrame.body.size());
      mBufferedBytes += static_cast<uint32_t>(aFrame.body.size());
      return true;
    case Kind::Fin:
      if (!mOpened || mReceivedFin || !aFrame.body.empty() ||
          aFrame.sequence != mNextReceive) {
        return Fail();
      }
      mReceivedFin = true;
      if (mPacket) {
        mPendingCredit = 0;
      }
      return true;
    case Kind::Reset:
      if (aFrame.sequence != 0 || !aFrame.body.empty()) {
        return Fail();
      }
      mReset = true;
      return true;
    case Kind::Credit: {
      if (aFrame.sequence != 0 || aFrame.body.size() != 4) {
        return Fail();
      }
      const uint32_t credit = ReadUint32(aFrame.body.data());
      if (credit == 0 || credit > mSendWindow - mSendCredit) {
        return Fail();
      }
      mSendCredit += credit;
      return true;
    }
    default:
      return Fail();
  }
}

bool StreamState::MakeData(const uint8_t* aData, size_t aLength,
                           Frame& aFrame) {
  if (IsReset() || mSentFin || !aData || aLength == 0 ||
      aLength > kMaxCell - kCellHeader - kFrameHeader ||
      aLength > mSendCredit) {
    return false;
  }
  Frame frame{Kind::Data, mId, mNextSend,
              std::vector<uint8_t>(aData, aData + aLength)};
  mNextSend += static_cast<uint32_t>(aLength);
  mSendCredit -= static_cast<uint32_t>(aLength);
  aFrame = std::move(frame);
  return true;
}

bool StreamState::MakeFin(Frame& aFrame) {
  if (IsReset() || mSentFin) {
    return false;
  }
  aFrame = {Kind::Fin, mId, mNextSend, {}};
  mSentFin = true;
  return true;
}

bool StreamState::MakeReset(Frame& aFrame) {
  if (mId == 0 || mReset) {
    return false;
  }
  aFrame = {Kind::Reset, mId, 0, {}};
  mReset = true;
  return true;
}

bool StreamState::Delivered(uint32_t aBytes) {
  if (IsReset() || aBytes == 0 || aBytes > mBufferedBytes) {
    return Fail();
  }
  mBufferedBytes -= aBytes;
  if (!mPacket || !mReceivedFin) {
    mPendingCredit += aBytes;
  }
  return true;
}

bool StreamState::TakeCredit(Frame& aFrame) {
  if (IsReset() || mPendingCredit == 0) {
    return false;
  }
  Frame frame{Kind::Credit, mId, 0, std::vector<uint8_t>(4)};
  WriteUint32(frame.body.data(), mPendingCredit);
  mReceiveCredit += mPendingCredit;
  mPendingCredit = 0;
  aFrame = std::move(frame);
  return true;
}

bool StreamState::IsDrained() const {
  return IsReset() || (mSentFin && mReceivedFin && mBufferedBytes == 0 &&
                       mPendingCredit == 0);
}

}  // namespace mozilla::naivefox::wire
