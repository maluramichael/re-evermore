#include "audio/sample_buffer.h"

#include <algorithm>

namespace evermore {
namespace audio {

void SampleBuffer::push(evermore::span<const std::int16_t> lr) {
    std::lock_guard<std::mutex> lock(mutex_);
    data_.insert(data_.end(), lr.begin(), lr.end());
    if (data_.size() > capacity_ * 2)
        data_.erase(data_.begin(), data_.end() - static_cast<std::ptrdiff_t>(capacity_ * 2));
}

void SampleBuffer::pull(std::int16_t* lr, std::size_t frames) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (filling_ && data_.size() >= prime_ * 2) filling_ = false;
    const std::size_t have = filling_ ? 0 : std::min(frames * 2, data_.size());
    std::copy_n(data_.begin(), have, lr);
    std::fill(lr + have, lr + frames * 2, std::int16_t{0});
    data_.erase(data_.begin(), data_.begin() + static_cast<std::ptrdiff_t>(have));
    if (have < frames * 2) filling_ = true;
}

void SampleBuffer::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    data_.clear();
    filling_ = true;
}

std::size_t SampleBuffer::size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return data_.size() / 2;
}

}  // namespace audio
}  // namespace evermore
