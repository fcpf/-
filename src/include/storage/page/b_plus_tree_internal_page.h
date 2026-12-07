//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/page/b_plus_tree_internal_page.h
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#pragma once

#include <queue>

#include "storage/page/b_plus_tree_page.h"

namespace bustub {

#define B_PLUS_TREE_INTERNAL_PAGE_TYPE BPlusTreeInternalPage<KeyType, ValueType, KeyComparator>
#define INTERNAL_PAGE_HEADER_SIZE 24
#define INTERNAL_PAGE_SIZE ((BUSTUB_PAGE_SIZE - INTERNAL_PAGE_HEADER_SIZE) / (sizeof(MappingType)))
/**
 * Store n indexed keys and n+1 child pointers (page_id) within internal page.
 * Pointer PAGE_ID(i) points to a subtree in which all keys K satisfy:
 * K(i) <= K < K(i+1).
 * NOTE: since the number of keys does not equal to number of child pointers,
 * the first key always remains invalid. That is to say, any search/lookup
 * should ignore the first key.
 *
 * Internal page format (keys are stored in increasing order):
 *  --------------------------------------------------------------------------
 * | HEADER | KEY(1)+PAGE_ID(1) | KEY(2)+PAGE_ID(2) | ... | KEY(n)+PAGE_ID(n) |
 *  --------------------------------------------------------------------------
 */
INDEX_TEMPLATE_ARGUMENTS
class BPlusTreeInternalPage : public BPlusTreePage {
 public:
  // must call initialize method after "create" a new node
  void Init(page_id_t page_id, page_id_t parent_id = INVALID_PAGE_ID, int max_size = INTERNAL_PAGE_SIZE);

  auto KeyAt(int index) const -> KeyType;
  void SetKeyAt(int index, const KeyType &key);
  auto ValueAt(int index) const -> ValueType;
  void SetValueAt(int index, const ValueType &value);

  /**
   * @brief 找到 key 应该进入的子页（返回子页 page id）。
   */
  auto Lookup(const KeyType &key, const KeyComparator &comparator) const -> ValueType;

  /**
   * @brief 返回 key 在内部页中的下标；找不到时返回最后一个小于等于 key 的下标。
   */
  auto LookupIndex(const KeyType &key, const KeyComparator &comparator) const -> int;

  /** @brief 在下标 index 处插入一个键值对。 */
  void InsertAt(int index, const KeyType &key, const ValueType &value);

  /**
   * @brief 在 old_value 对应的位置之后插入新的 (new_key, new_value)。
   * @return 新元素插入的下标。
   */
  auto InsertNodeAfter(const ValueType &old_value, const KeyType &new_key, const ValueType &new_value) -> int;

  /** @brief 删除下标处的键值对。 */
  void RemoveAt(int index);

  /** @brief 将本页后一半键值对搬到 recipient。 */
  void MoveHalfTo(BPlusTreeInternalPage *recipient);

  /** @brief 将本页所有键值对追加到 recipient 末尾，middle_key 作为分隔键。 */
  void MoveAllTo(BPlusTreeInternalPage *recipient, const KeyType &middle_key);

  /** @brief 将本页第一个键值对搬到 recipient 末尾。 */
  void MoveFirstToEndOf(BPlusTreeInternalPage *recipient, const KeyType &middle_key);

  /** @brief 将本页最后一个键值对搬到 recipient 开头。 */
  void MoveLastToFrontOf(BPlusTreeInternalPage *recipient, const KeyType &middle_key);

 private:
  // Flexible array member for page data.
  MappingType array_[1];
};
}  // namespace bustub
