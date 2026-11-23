//===----------------------------------------------------------------------===//
//
//                         BusTub
//
// lru_k_replacer.cpp
//
// Identification: src/buffer/lru_k_replacer.cpp
//
// Copyright (c) 2015-2022, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//

#include "buffer/lru_k_replacer.h"

#include <exception>
#include <utility>

namespace bustub {

LRUKReplacer::LRUKReplacer(size_t num_frames, size_t k) : replacer_size_(num_frames), k_(k) {}

/**
 * 把帧从它当前所在的队列（历史队列或缓存队列）中摘除，但不改动 curr_size_ 与 is_evictable_。
 * 调用者必须已持有 latch_。
 */
void LRUKReplacer::DetachFromLists(frame_id_t frame_id) {
  auto hist_it = history_map_.find(frame_id);
  if (hist_it != history_map_.end()) {
    history_list_.erase(hist_it->second);
    history_map_.erase(hist_it);
    return;
  }
  auto cache_it = cache_map_.find(frame_id);
  if (cache_it != cache_map_.end()) {
    cache_list_.erase(cache_it->second);
    cache_map_.erase(cache_it);
  }
}

/**
 * 按 K-time 把帧插入缓存队列的正确位置。
 *
 * cache_list_ 从 front 到 back 按 K-time 严格降序排列：
 *   front —— K-time 最大（最近才成为热点）—— 最不该被淘汰
 *   back  —— K-time 最小（最早成为热点）  —— 后退 k-距离最大，最先被淘汰
 *
 * 调用者必须已持有 latch_，且该帧访问次数 >= k。
 */
void LRUKReplacer::InsertIntoCacheOrdered(frame_id_t frame_id) {
  // 访问次数 >= k 时，access_ts_ 恰好保存最近 k 次访问时间戳，
  // front 即第 k 次最近访问的时间，也就是 K-time。
  const size_t k_time = access_ts_[frame_id].front();
  auto pos = cache_list_.begin();
  while (pos != cache_list_.end() && access_ts_[*pos].front() > k_time) {
    ++pos;
  }
  cache_map_[frame_id] = cache_list_.insert(pos, frame_id);
}

/**
 * 淘汰后退 k-距离最大的可淘汰帧。
 * 访问次数小于 k 的帧后退 k-距离为 +inf，优先级高于缓存队列中的任何帧。
 */
auto LRUKReplacer::Evict(frame_id_t *frame_id) -> bool {
  std::scoped_lock<std::mutex> lock(latch_);

  if (curr_size_ == 0) {
    return false;
  }

  // 第一优先：历史队列。队列 back 是最早访问的帧，+inf 之间按 LRU 比较。
  for (auto it = history_list_.rbegin(); it != history_list_.rend(); ++it) {
    if (is_evictable_[*it]) {
      // 必须先拷贝出帧号：*it 是指向链表节点的引用，erase 之后即失效。
      const frame_id_t victim = *it;
      *frame_id = victim;
      history_list_.erase(history_map_[victim]);
      history_map_.erase(victim);
      access_count_[victim] = 0;
      access_ts_[victim].clear();
      is_evictable_[victim] = false;
      curr_size_--;
      return true;
    }
  }

  // 第二优先：缓存队列。淘汰 K-time 最小的帧，即队列 back。
  for (auto it = cache_list_.rbegin(); it != cache_list_.rend(); ++it) {
    if (is_evictable_[*it]) {
      const frame_id_t victim = *it;
      *frame_id = victim;
      cache_list_.erase(cache_map_[victim]);
      cache_map_.erase(victim);
      access_count_[victim] = 0;
      access_ts_[victim].clear();
      is_evictable_[victim] = false;
      curr_size_--;
      return true;
    }
  }

  return false;
}

/**
 * 记录一次访问：打时间戳、更新访问次数、维护所属队列。
 */
void LRUKReplacer::RecordAccess(frame_id_t frame_id) {
  std::scoped_lock<std::mutex> lock(latch_);

  if (frame_id >= static_cast<int>(replacer_size_)) {
    throw std::exception();
  }

  if (k_ == 0) {
    return;
  }

  access_count_[frame_id]++;

  // 只保留最近 k 次访问的时间戳，front() 就是 K-time
  auto &timestamps = access_ts_[frame_id];
  timestamps.push_back(current_timestamp_++);
  if (timestamps.size() > k_) {
    timestamps.pop_front();
  }

  if (access_count_[frame_id] < k_) {
    // 尚未达到 k 次：留在历史队列，位置按首次访问时间固定不动
    if (history_map_.find(frame_id) == history_map_.end()) {
      history_list_.push_front(frame_id);
      history_map_[frame_id] = history_list_.begin();
    }
    return;
  }

  // 达到或超过 k 次：进入缓存队列，并按新的 K-time 重新排序。
  // K-time 会随每次新访问向后滑动（第 k 次最近访问一直在变），
  // 所以已缓存的帧也要重新定位，不能简单当成 LRU 处理。
  DetachFromLists(frame_id);
  InsertIntoCacheOrdered(frame_id);
}

/**
 * 设置帧是否可淘汰，并同步维护 curr_size_。
 */
void LRUKReplacer::SetEvictable(frame_id_t frame_id, bool set_evictable) {
  std::scoped_lock<std::mutex> lock(latch_);

  if (frame_id >= static_cast<int>(replacer_size_)) {
    throw std::exception();
  }

  // 未被访问过（或已被淘汰/移除）的帧直接忽略
  if (access_count_[frame_id] == 0) {
    return;
  }

  if (set_evictable != is_evictable_[frame_id]) {
    curr_size_ += (set_evictable ? 1 : -1);
  }
  is_evictable_[frame_id] = set_evictable;
}

/**
 * 移除指定帧及其全部访问历史。与 Evict 不同，这里不按后退 k-距离挑选。
 */
void LRUKReplacer::Remove(frame_id_t frame_id) {
  std::scoped_lock<std::mutex> lock(latch_);

  if (frame_id >= static_cast<int>(replacer_size_)) {
    throw std::exception();
  }

  if (access_count_[frame_id] == 0) {
    return;
  }

  if (!is_evictable_[frame_id]) {
    throw std::exception();
  }

  DetachFromLists(frame_id);
  access_count_[frame_id] = 0;
  access_ts_[frame_id].clear();
  is_evictable_[frame_id] = false;
  curr_size_--;
}

auto LRUKReplacer::Size() -> size_t {
  std::scoped_lock<std::mutex> lock(latch_);
  return curr_size_;
}

}  // namespace bustub
