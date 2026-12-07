//===----------------------------------------------------------------------===//
//
//                         CMU-DB Project (15-445/645)
//                         ***DO NO SHARE PUBLICLY***
//
// Identification: src/include/page/b_plus_tree_leaf_page.h
//
// Copyright (c) 2018, Carnegie Mellon University Database Group
//
//===----------------------------------------------------------------------===//
#pragma once

#include <utility>
#include <vector>

#include "storage/page/b_plus_tree_page.h"

namespace bustub {

#define B_PLUS_TREE_LEAF_PAGE_TYPE BPlusTreeLeafPage<KeyType, ValueType, KeyComparator>
#define LEAF_PAGE_HEADER_SIZE 28
#define LEAF_PAGE_SIZE ((BUSTUB_PAGE_SIZE - LEAF_PAGE_HEADER_SIZE) / sizeof(MappingType))

/**
 * Store indexed key and record id(record id = page id combined with slot id,
 * see include/common/rid.h for detailed implementation) together within leaf
 * page. Only support unique key.
 *
 * Leaf page format (keys are stored in order):
 *  ----------------------------------------------------------------------
 * | HEADER | KEY(1) + RID(1) | KEY(2) + RID(2) | ... | KEY(n) + RID(n)
 *  ----------------------------------------------------------------------
 *
 *  Header format (size in byte, 28 bytes in total):
 *  ---------------------------------------------------------------------
 * | PageType (4) | LSN (4) | CurrentSize (4) | MaxSize (4) |
 *  ---------------------------------------------------------------------
 *  -----------------------------------------------
 * | ParentPageId (4) | PageId (4) | NextPageId (4)
 *  -----------------------------------------------
 */
INDEX_TEMPLATE_ARGUMENTS
class BPlusTreeLeafPage : public BPlusTreePage {
 public:
  // After creating a new leaf page from buffer pool, must call initialize
  // method to set default values
  void Init(page_id_t page_id, page_id_t parent_id = INVALID_PAGE_ID, int max_size = LEAF_PAGE_SIZE);

  // helper methods
  auto GetNextPageId() const -> page_id_t;
  void SetNextPageId(page_id_t next_page_id);
  auto KeyAt(int index) const -> KeyType;
  auto ValueAt(int index) const -> ValueType;
  auto ItemAt(int index) const -> const MappingType &;
  void SetKeyAt(int index, const KeyType &key);
  void SetValueAt(int index, const ValueType &value);

  /**
   * @brief 在叶子页中二分查找 key。
   * @return key 所在下标；不存在时返回 -1。
   */
  auto Lookup(const KeyType &key, const KeyComparator &comparator) const -> int;

  /**
   * @brief 按键有序插入一个键值对。
   * @return 插入位置下标。
   */
  auto Insert(const KeyType &key, const ValueType &value, const KeyComparator &comparator) -> int;

  /** @brief 删除下标处的键值对，后面的元素前移。 */
  void RemoveAt(int index);

  /** @brief 将本页后一半键值对搬到 recipient，并维护叶子链表指针。 */
  void MoveHalfTo(BPlusTreeLeafPage *recipient);

  /** @brief 将本页所有键值对追加到 recipient 末尾。 */
  void MoveAllTo(BPlusTreeLeafPage *recipient);

  /** @brief 将本页第一个键值对搬到 recipient 末尾。 */
  void MoveFirstToEndOf(BPlusTreeLeafPage *recipient);

  /** @brief 将本页最后一个键值对搬到 recipient 开头。 */
  void MoveLastToFrontOf(BPlusTreeLeafPage *recipient);

 private:
  page_id_t next_page_id_;
  // Flexible array member for page data.
  MappingType array_[1];
};
}  // namespace bustub
