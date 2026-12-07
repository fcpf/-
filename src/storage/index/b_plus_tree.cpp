#include <string>
#include <utility>
#include <vector>

#include "common/exception.h"
#include "common/logger.h"
#include "common/rid.h"
#include "storage/index/b_plus_tree.h"
#include "storage/page/header_page.h"

namespace bustub {
INDEX_TEMPLATE_ARGUMENTS
BPLUSTREE_TYPE::BPlusTree(std::string name, BufferPoolManager *buffer_pool_manager, const KeyComparator &comparator,
                          int leaf_max_size, int internal_max_size)
    : index_name_(std::move(name)),
      root_page_id_(INVALID_PAGE_ID),
      buffer_pool_manager_(buffer_pool_manager),
      comparator_(comparator),
      leaf_max_size_(leaf_max_size),
      internal_max_size_(internal_max_size) {
  if (leaf_max_size_ > LEAF_PAGE_SIZE) {
    leaf_max_size_ = LEAF_PAGE_SIZE;
  }
  if (internal_max_size_ > INTERNAL_PAGE_SIZE) {
    internal_max_size_ = INTERNAL_PAGE_SIZE;
  }
}

/*
 * Helper function to decide whether current b+tree is empty
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::IsEmpty() const -> bool { return root_page_id_ == INVALID_PAGE_ID; }

/*****************************************************************************
 * 私有辅助函数
 *****************************************************************************/

/** @brief 从根开始找到 key 所在的叶子页，返回时该页已经加读锁。 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::FindLeafPage(const KeyType &key, bool leftmost) -> Page * {
  Page *page = buffer_pool_manager_->FetchPage(root_page_id_);
  page->RLatch();
  auto node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto internal = reinterpret_cast<InternalPage *>(node);
    page_id_t child_id = leftmost ? internal->ValueAt(0) : internal->Lookup(key, comparator_);
    Page *child = buffer_pool_manager_->FetchPage(child_id);
    child->RLatch();
    page->RUnlatch();
    buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
    page = child;
    node = reinterpret_cast<BPlusTreePage *>(child->GetData());
  }
  return page;
}

/** @brief 统一释放一组页面的写锁并标记脏页。 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UnlockPages(const std::vector<Page *> &pages) {
  for (auto *page : pages) {
    if (page == nullptr) {
      continue;
    }
    page->WUnlatch();
    buffer_pool_manager_->UnpinPage(page->GetPageId(), true);
  }
}

/** @brief 把内部页所有子页的 parent id 指向它自己。 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UpdateChildrenParentId(InternalPage *page) {
  for (int i = 0; i < page->GetSize(); i++) {
    page_id_t child_id = page->ValueAt(i);
    Page *child = buffer_pool_manager_->FetchPage(child_id);
    reinterpret_cast<BPlusTreePage *>(child->GetData())->SetParentPageId(page->GetPageId());
    buffer_pool_manager_->UnpinPage(child_id, true);
  }
}

/** @brief 在内部页里找到某个子页对应的下标。 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::IndexInParent(InternalPage *parent, page_id_t child_id) -> int {
  for (int i = 0; i < parent->GetSize(); i++) {
    if (parent->ValueAt(i) == child_id) {
      return i;
    }
  }
  return -1;
}

/*****************************************************************************
 * SEARCH
 *****************************************************************************/
/*
 * Return the only value that associated with input key
 * This method is used for point query
 * @return : true means key exists
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetValue(const KeyType &key, std::vector<ValueType> *result, Transaction *transaction) -> bool {
  if (IsEmpty()) {
    return false;
  }
  Page *page = FindLeafPage(key);
  auto leaf = reinterpret_cast<LeafPage *>(page->GetData());
  int index = leaf->Lookup(key, comparator_);
  if (index != -1) {
    result->push_back(leaf->ValueAt(index));
  }
  page->RUnlatch();
  buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
  return index != -1;
}

/*****************************************************************************
 * INSERTION
 *****************************************************************************/
/*
 * Insert constant key & value pair into b+ tree
 * if current tree is empty, start new tree, update root page id and insert
 * entry, otherwise insert into leaf page.
 * @return: since we only support unique key, if user try to insert duplicate
 * keys return false, otherwise return true.
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Insert(const KeyType &key, const ValueType &value, Transaction *transaction) -> bool {
  if (IsEmpty()) {
    page_id_t root_id;
    Page *page = buffer_pool_manager_->NewPage(&root_id);
    if (page == nullptr) {
      return false;
    }
    page->WLatch();
    auto leaf = reinterpret_cast<LeafPage *>(page->GetData());
    leaf->Init(root_id, INVALID_PAGE_ID, leaf_max_size_);
    leaf->Insert(key, value, comparator_);
    root_page_id_ = root_id;
    page->WUnlatch();
    buffer_pool_manager_->UnpinPage(root_id, true);
    UpdateRootPageId(1);
    return true;
  }

  // 悲观加锁：一路持有到叶子页
  std::vector<Page *> path;
  Page *page = buffer_pool_manager_->FetchPage(root_page_id_);
  page->WLatch();
  path.push_back(page);
  auto node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto internal = reinterpret_cast<InternalPage *>(node);
    Page *child = buffer_pool_manager_->FetchPage(internal->Lookup(key, comparator_));
    child->WLatch();
    path.push_back(child);
    node = reinterpret_cast<BPlusTreePage *>(child->GetData());
  }

  auto leaf = reinterpret_cast<LeafPage *>(node);
  if (leaf->Lookup(key, comparator_) != -1) {
    UnlockPages(path);
    return false;
  }
  leaf->Insert(key, value, comparator_);

  std::vector<Page *> new_pages;
  if (leaf->GetSize() == leaf->GetMaxSize()) {
    // 叶子页写满，分裂
    page_id_t new_leaf_id;
    Page *new_page = buffer_pool_manager_->NewPage(&new_leaf_id);
    new_page->WLatch();
    new_pages.push_back(new_page);
    auto new_leaf = reinterpret_cast<LeafPage *>(new_page->GetData());
    new_leaf->Init(new_leaf_id, leaf->GetParentPageId(), leaf_max_size_);
    leaf->MoveHalfTo(new_leaf);

    KeyType up_key = new_leaf->KeyAt(0);
    Page *new_child = new_page;
    auto level = static_cast<int>(path.size()) - 1;
    while (true) {
      if (level == 0) {
        // 根节点分裂：创建新的根
        page_id_t new_root_id;
        Page *root_page = buffer_pool_manager_->NewPage(&new_root_id);
        root_page->WLatch();
        new_pages.push_back(root_page);
        auto root = reinterpret_cast<InternalPage *>(root_page->GetData());
        root->Init(new_root_id, INVALID_PAGE_ID, internal_max_size_);
        root->SetKeyAt(0, KeyType());
        root->SetValueAt(0, path[0]->GetPageId());
        root->SetKeyAt(1, up_key);
        root->SetValueAt(1, new_child->GetPageId());
        root->SetSize(2);
        reinterpret_cast<BPlusTreePage *>(path[0]->GetData())->SetParentPageId(new_root_id);
        reinterpret_cast<BPlusTreePage *>(new_child->GetData())->SetParentPageId(new_root_id);
        root_page_id_ = new_root_id;
        UpdateRootPageId(0);
        break;
      }

      Page *parent_page = path[level - 1];
      auto parent = reinterpret_cast<InternalPage *>(parent_page->GetData());
      parent->InsertNodeAfter(path[level]->GetPageId(), up_key, new_child->GetPageId());
      reinterpret_cast<BPlusTreePage *>(new_child->GetData())->SetParentPageId(parent_page->GetPageId());
      if (parent->GetSize() < parent->GetMaxSize()) {
        break;
      }

      // 内部页写满，继续向上分裂
      page_id_t new_parent_id;
      Page *new_parent_page = buffer_pool_manager_->NewPage(&new_parent_id);
      new_parent_page->WLatch();
      new_pages.push_back(new_parent_page);
      auto new_parent = reinterpret_cast<InternalPage *>(new_parent_page->GetData());
      new_parent->Init(new_parent_id, parent->GetParentPageId(), internal_max_size_);
      parent->MoveHalfTo(new_parent);
      UpdateChildrenParentId(new_parent);
      up_key = new_parent->KeyAt(0);
      new_child = new_parent_page;
      level--;
    }
  }

  UnlockPages(path);
  UnlockPages(new_pages);
  return true;
}

/*****************************************************************************
 * REMOVE
 *****************************************************************************/
/*
 * Delete key & value pair associated with input key
 * If current tree is empty, return immdiately.
 * If not, User needs to first find the right leaf page as deletion target, then
 * delete entry from leaf page. Remember to deal with redistribute or merge if
 * necessary.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Remove(const KeyType &key, Transaction *transaction) {
  if (IsEmpty()) {
    return;
  }

  std::vector<Page *> path;
  Page *page = buffer_pool_manager_->FetchPage(root_page_id_);
  page->WLatch();
  path.push_back(page);
  auto node = reinterpret_cast<BPlusTreePage *>(page->GetData());
  while (!node->IsLeafPage()) {
    auto internal = reinterpret_cast<InternalPage *>(node);
    Page *child = buffer_pool_manager_->FetchPage(internal->Lookup(key, comparator_));
    child->WLatch();
    path.push_back(child);
    node = reinterpret_cast<BPlusTreePage *>(child->GetData());
  }

  auto leaf = reinterpret_cast<LeafPage *>(node);
  int index = leaf->Lookup(key, comparator_);
  if (index == -1) {
    UnlockPages(path);
    return;
  }
  leaf->RemoveAt(index);

  auto level = static_cast<int>(path.size()) - 1;
  while (level > 0) {
    auto current = reinterpret_cast<BPlusTreePage *>(path[level]->GetData());
    if (current->IsRootPage() || current->GetSize() >= current->GetMinSize()) {
      break;
    }

    Page *parent_page = path[level - 1];
    auto parent = reinterpret_cast<InternalPage *>(parent_page->GetData());
    int pos = IndexInParent(parent, path[level]->GetPageId());
    Page *left_page = nullptr;
    Page *right_page = nullptr;
    if (pos > 0) {
      left_page = buffer_pool_manager_->FetchPage(parent->ValueAt(pos - 1));
      left_page->WLatch();
    }
    if (pos < parent->GetSize() - 1) {
      right_page = buffer_pool_manager_->FetchPage(parent->ValueAt(pos + 1));
      right_page->WLatch();
    }

    bool fixed = false;

    // 先尝试向左兄弟借
    if (left_page != nullptr) {
      auto left_node = reinterpret_cast<BPlusTreePage *>(left_page->GetData());
      if (left_node->GetSize() > left_node->GetMinSize()) {
        if (current->IsLeafPage()) {
          auto left_leaf = reinterpret_cast<LeafPage *>(left_page->GetData());
          auto current_leaf = reinterpret_cast<LeafPage *>(current);
          left_leaf->MoveLastToFrontOf(current_leaf);
          parent->SetKeyAt(pos, current_leaf->KeyAt(0));
        } else {
          auto left_internal = reinterpret_cast<InternalPage *>(left_page->GetData());
          auto current_internal = reinterpret_cast<InternalPage *>(current);
          KeyType moved_key = left_internal->KeyAt(left_internal->GetSize() - 1);
          left_internal->MoveLastToFrontOf(current_internal, parent->KeyAt(pos));
          parent->SetKeyAt(pos, moved_key);
          page_id_t moved_child = current_internal->ValueAt(0);
          Page *moved_page = buffer_pool_manager_->FetchPage(moved_child);
          reinterpret_cast<BPlusTreePage *>(moved_page->GetData())->SetParentPageId(current->GetPageId());
          buffer_pool_manager_->UnpinPage(moved_child, true);
        }
        fixed = true;
      }
    }

    // 再尝试向右兄弟借
    if (!fixed && right_page != nullptr) {
      auto right_node = reinterpret_cast<BPlusTreePage *>(right_page->GetData());
      if (right_node->GetSize() > right_node->GetMinSize()) {
        if (current->IsLeafPage()) {
          auto right_leaf = reinterpret_cast<LeafPage *>(right_page->GetData());
          auto current_leaf = reinterpret_cast<LeafPage *>(current);
          right_leaf->MoveFirstToEndOf(current_leaf);
          parent->SetKeyAt(pos + 1, right_leaf->KeyAt(0));
        } else {
          auto right_internal = reinterpret_cast<InternalPage *>(right_page->GetData());
          auto current_internal = reinterpret_cast<InternalPage *>(current);
          right_internal->MoveFirstToEndOf(current_internal, parent->KeyAt(pos + 1));
          parent->SetKeyAt(pos + 1, right_internal->KeyAt(0));
          page_id_t moved_child = current_internal->ValueAt(current_internal->GetSize() - 1);
          Page *moved_page = buffer_pool_manager_->FetchPage(moved_child);
          reinterpret_cast<BPlusTreePage *>(moved_page->GetData())->SetParentPageId(current->GetPageId());
          buffer_pool_manager_->UnpinPage(moved_child, true);
        }
        fixed = true;
      }
    }

    // 借不到就合并
    if (!fixed) {
      if (right_page != nullptr) {
        // 把右兄弟并进当前页
        if (current->IsLeafPage()) {
          auto right_leaf = reinterpret_cast<LeafPage *>(right_page->GetData());
          auto current_leaf = reinterpret_cast<LeafPage *>(current);
          right_leaf->MoveAllTo(current_leaf);
          current_leaf->SetNextPageId(right_leaf->GetNextPageId());
        } else {
          auto right_internal = reinterpret_cast<InternalPage *>(right_page->GetData());
          auto current_internal = reinterpret_cast<InternalPage *>(current);
          right_internal->MoveAllTo(current_internal, parent->KeyAt(pos + 1));
          UpdateChildrenParentId(current_internal);
        }
        parent->RemoveAt(pos + 1);
        page_id_t right_id = right_page->GetPageId();
        right_page->WUnlatch();
        buffer_pool_manager_->UnpinPage(right_id, true);
        buffer_pool_manager_->DeletePage(right_id);
        right_page = nullptr;
      } else {
        // 把当前页并进左兄弟
        auto left_leaf = reinterpret_cast<LeafPage *>(left_page->GetData());
        if (current->IsLeafPage()) {
          auto current_leaf = reinterpret_cast<LeafPage *>(current);
          current_leaf->MoveAllTo(left_leaf);
          left_leaf->SetNextPageId(current_leaf->GetNextPageId());
        } else {
          auto left_internal = reinterpret_cast<InternalPage *>(left_page->GetData());
          auto current_internal = reinterpret_cast<InternalPage *>(current);
          current_internal->MoveAllTo(left_internal, parent->KeyAt(pos));
          UpdateChildrenParentId(left_internal);
        }
        parent->RemoveAt(pos);
        page_id_t current_id = path[level]->GetPageId();
        path[level]->WUnlatch();
        buffer_pool_manager_->UnpinPage(current_id, true);
        buffer_pool_manager_->DeletePage(current_id);
        path[level] = nullptr;
      }
    }

    if (left_page != nullptr) {
      page_id_t left_id = left_page->GetPageId();
      left_page->WUnlatch();
      buffer_pool_manager_->UnpinPage(left_id, true);
    }
    if (right_page != nullptr) {
      page_id_t right_id = right_page->GetPageId();
      right_page->WUnlatch();
      buffer_pool_manager_->UnpinPage(right_id, true);
    }
    level--;
  }

  // 处理根节点：内部根只剩一个孩子，或叶子根被删空
  Page *root_page = path[0];
  if (root_page != nullptr) {
    auto root_node = reinterpret_cast<BPlusTreePage *>(root_page->GetData());
    if (!root_node->IsLeafPage() && root_node->GetSize() == 1) {
      auto root_internal = reinterpret_cast<InternalPage *>(root_node);
      page_id_t child_id = root_internal->ValueAt(0);
      page_id_t old_root_id = root_page->GetPageId();
      root_page_id_ = child_id;
      Page *child = nullptr;
      for (auto *candidate : path) {
        if (candidate != nullptr && candidate->GetPageId() == child_id) {
          child = candidate;
          break;
        }
      }
      if (child != nullptr) {
        // 该子页已经在 path 中被我们持有写锁，直接改父指针即可
        reinterpret_cast<BPlusTreePage *>(child->GetData())->SetParentPageId(INVALID_PAGE_ID);
      } else {
        Page *child_page = buffer_pool_manager_->FetchPage(child_id);
        child_page->WLatch();
        reinterpret_cast<BPlusTreePage *>(child_page->GetData())->SetParentPageId(INVALID_PAGE_ID);
        child_page->WUnlatch();
        buffer_pool_manager_->UnpinPage(child_id, true);
      }
      UpdateRootPageId(0);
      root_page->WUnlatch();
      buffer_pool_manager_->UnpinPage(old_root_id, false);
      buffer_pool_manager_->DeletePage(old_root_id);
      path[0] = nullptr;
    } else if (root_node->IsLeafPage() && root_node->GetSize() == 0) {
      page_id_t old_root_id = root_page->GetPageId();
      root_page_id_ = INVALID_PAGE_ID;
      root_page->WUnlatch();
      buffer_pool_manager_->UnpinPage(old_root_id, false);
      buffer_pool_manager_->DeletePage(old_root_id);
      path[0] = nullptr;
    }
  }

  UnlockPages(path);
}

/*****************************************************************************
 * INDEX ITERATOR
 *****************************************************************************/
/*
 * Input parameter is void, find the leaftmost leaf page first, then construct
 * index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin() -> INDEXITERATOR_TYPE {
  if (IsEmpty()) {
    return INDEXITERATOR_TYPE();
  }
  Page *page = FindLeafPage(KeyType(), true);
  auto leaf = reinterpret_cast<LeafPage *>(page->GetData());
  if (leaf->GetSize() == 0) {
    page->RUnlatch();
    buffer_pool_manager_->UnpinPage(page->GetPageId(), false);
    return INDEXITERATOR_TYPE();
  }
  return INDEXITERATOR_TYPE(buffer_pool_manager_, page, 0);
}

/*
 * Input parameter is low key, find the leaf page that contains the input key
 * first, then construct index iterator
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::Begin(const KeyType &key) -> INDEXITERATOR_TYPE {
  if (IsEmpty()) {
    return INDEXITERATOR_TYPE();
  }
  Page *page = FindLeafPage(key);
  auto leaf = reinterpret_cast<LeafPage *>(page->GetData());
  int index = 0;
  while (index < leaf->GetSize() && comparator_(leaf->KeyAt(index), key) < 0) {
    index++;
  }
  INDEXITERATOR_TYPE it(buffer_pool_manager_, page, index);
  if (index >= leaf->GetSize()) {
    ++it;
  }
  return it;
}

/*
 * Input parameter is void, construct an index iterator representing the end
 * of the key/value pair in the leaf node
 * @return : index iterator
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::End() -> INDEXITERATOR_TYPE { return INDEXITERATOR_TYPE(); }

/**
 * @return Page id of the root of this tree
 */
INDEX_TEMPLATE_ARGUMENTS
auto BPLUSTREE_TYPE::GetRootPageId() -> page_id_t { return root_page_id_; }

/*****************************************************************************
 * UTILITIES AND DEBUG
 *****************************************************************************/
/*
 * Update/Insert root page id in header page(where page_id = 0, header_page is
 * defined under include/page/header_page.h)
 * Call this method everytime root page id is changed.
 * @parameter: insert_record      defualt value is false. When set to true,
 * insert a record <index_name, root_page_id> into header page instead of
 * updating it.
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::UpdateRootPageId(int insert_record) {
  auto *header_page = static_cast<HeaderPage *>(buffer_pool_manager_->FetchPage(HEADER_PAGE_ID));
  if (insert_record != 0) {
    // create a new record<index_name + root_page_id> in header_page
    header_page->InsertRecord(index_name_, root_page_id_);
  } else {
    // update root_page_id in header_page
    header_page->UpdateRecord(index_name_, root_page_id_);
  }
  buffer_pool_manager_->UnpinPage(HEADER_PAGE_ID, true);
}

/*
 * This method is used for test only
 * Read data from file and insert one by one
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::InsertFromFile(const std::string &file_name, Transaction *transaction) {
  int64_t key;
  std::ifstream input(file_name);
  while (input) {
    input >> key;

    KeyType index_key;
    index_key.SetFromInteger(key);
    RID rid(key);
    Insert(index_key, rid, transaction);
  }
}
/*
 * This method is used for test only
 * Read data from file and remove one by one
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::RemoveFromFile(const std::string &file_name, Transaction *transaction) {
  int64_t key;
  std::ifstream input(file_name);
  while (input) {
    input >> key;
    KeyType index_key;
    index_key.SetFromInteger(key);
    Remove(index_key, transaction);
  }
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Draw(BufferPoolManager *bpm, const std::string &outf) {
  if (IsEmpty()) {
    LOG_WARN("Draw an empty tree");
    return;
  }
  std::ofstream out(outf);
  out << "digraph G {" << std::endl;
  ToGraph(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_page_id_)->GetData()), bpm, out);
  out << "}" << std::endl;
  out.flush();
  out.close();
}

/**
 * This method is used for debug only, You don't need to modify
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::Print(BufferPoolManager *bpm) {
  if (IsEmpty()) {
    LOG_WARN("Print an empty tree");
    return;
  }
  ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(root_page_id_)->GetData()), bpm);
}

/**
 * This method is used for debug only, You don't need to modify
 * @tparam KeyType
 * @tparam ValueType
 * @tparam KeyComparator
 * @param page
 * @param bpm
 * @param out
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ToGraph(BPlusTreePage *page, BufferPoolManager *bpm, std::ofstream &out) const {
  std::string leaf_prefix("LEAF_");
  std::string internal_prefix("INT_");
  if (page->IsLeafPage()) {
    auto *leaf = reinterpret_cast<LeafPage *>(page);
    // Print node name
    out << leaf_prefix << leaf->GetPageId();
    // Print node properties
    out << "[shape=plain color=green ";
    // Print data of the node
    out << "label=<<TABLE BORDER=\"0\" CELLBORDER=\"1\" CELLSPACING=\"0\" CELLPADDING=\"4\">\n";
    // Print data
    out << "<TR><TD COLSPAN=\"" << leaf->GetSize() << "\">P=" << leaf->GetPageId() << "</TD></TR>\n";
    out << "<TR><TD COLSPAN=\"" << leaf->GetSize() << "\">"
        << "max_size=" << leaf->GetMaxSize() << ",min_size=" << leaf->GetMinSize() << ",size=" << leaf->GetSize()
        << "</TD></TR>\n";
    out << "<TR>";
    for (int i = 0; i < leaf->GetSize(); i++) {
      out << "<TD>" << leaf->KeyAt(i) << "</TD>\n";
    }
    out << "</TR>";
    // Print table end
    out << "</TABLE>>];\n";
    // Print Leaf node link if there is a next page
    if (leaf->GetNextPageId() != INVALID_PAGE_ID) {
      out << leaf_prefix << leaf->GetPageId() << " -> " << leaf_prefix << leaf->GetNextPageId() << ";\n";
      out << "{rank=same " << leaf_prefix << leaf->GetPageId() << " " << leaf_prefix << leaf->GetNextPageId() << "};\n";
    }

    // Print parent links if there is a parent
    if (leaf->GetParentPageId() != INVALID_PAGE_ID) {
      out << internal_prefix << leaf->GetParentPageId() << ":p" << leaf->GetPageId() << " -> " << leaf_prefix
          << leaf->GetPageId() << ";\n";
    }
  } else {
    auto *inner = reinterpret_cast<InternalPage *>(page);
    // Print node name
    out << internal_prefix << inner->GetPageId();
    // Print node properties
    out << "[shape=plain color=pink ";  // why not?
    // Print data of the node
    out << "label=<<TABLE BORDER=\"0\" CELLBORDER=\"1\" CELLSPACING=\"0\" CELLPADDING=\"4\">\n";
    // Print data
    out << "<TR><TD COLSPAN=\"" << inner->GetSize() << "\">P=" << inner->GetPageId() << "</TD></TR>\n";
    out << "<TR><TD COLSPAN=\"" << inner->GetSize() << "\">"
        << "max_size=" << inner->GetMaxSize() << ",min_size=" << inner->GetMinSize() << ",size=" << inner->GetSize()
        << "</TD></TR>\n";
    out << "<TR>";
    for (int i = 0; i < inner->GetSize(); i++) {
      out << "<TD PORT=\"p" << inner->ValueAt(i) << "\">";
      if (i > 0) {
        out << inner->KeyAt(i);
      } else {
        out << " ";
      }
      out << "</TD>\n";
    }
    out << "</TR>";
    // Print table end
    out << "</TABLE>>];\n";
    // Print Parent link
    if (inner->GetParentPageId() != INVALID_PAGE_ID) {
      out << internal_prefix << inner->GetParentPageId() << ":p" << inner->GetPageId() << " -> " << internal_prefix
          << inner->GetPageId() << ";\n";
    }
    // Print leaves
    for (int i = 0; i < inner->GetSize(); i++) {
      auto child_page = reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(inner->ValueAt(i))->GetData());
      ToGraph(child_page, bpm, out);
      if (i > 0) {
        auto sibling_page = reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(inner->ValueAt(i - 1))->GetData());
        if (!sibling_page->IsLeafPage() && !child_page->IsLeafPage()) {
          out << "{rank=same " << internal_prefix << sibling_page->GetPageId() << " " << internal_prefix
              << child_page->GetPageId() << "};\n";
        }
        bpm->UnpinPage(sibling_page->GetPageId(), false);
      }
    }
  }
  bpm->UnpinPage(page->GetPageId(), false);
}

/**
 * This function is for debug only, you don't need to modify
 * @tparam KeyType
 * @tparam ValueType
 * @tparam KeyComparator
 * @param page
 * @param bpm
 */
INDEX_TEMPLATE_ARGUMENTS
void BPLUSTREE_TYPE::ToString(BPlusTreePage *page, BufferPoolManager *bpm) const {
  if (page->IsLeafPage()) {
    auto *leaf = reinterpret_cast<LeafPage *>(page);
    std::cout << "Leaf Page: " << leaf->GetPageId() << " parent: " << leaf->GetParentPageId()
              << " next: " << leaf->GetNextPageId() << std::endl;
    for (int i = 0; i < leaf->GetSize(); i++) {
      std::cout << leaf->KeyAt(i) << ",";
    }
    std::cout << std::endl;
    std::cout << std::endl;
  } else {
    auto *internal = reinterpret_cast<InternalPage *>(page);
    std::cout << "Internal Page: " << internal->GetPageId() << " parent: " << internal->GetParentPageId() << std::endl;
    for (int i = 0; i < internal->GetSize(); i++) {
      std::cout << internal->KeyAt(i) << ": " << internal->ValueAt(i) << ",";
    }
    std::cout << std::endl;
    std::cout << std::endl;
    for (int i = 0; i < internal->GetSize(); i++) {
      ToString(reinterpret_cast<BPlusTreePage *>(bpm->FetchPage(internal->ValueAt(i))->GetData()), bpm);
    }
  }
  bpm->UnpinPage(page->GetPageId(), false);
}

template class BPlusTree<GenericKey<4>, RID, GenericComparator<4>>;
template class BPlusTree<GenericKey<8>, RID, GenericComparator<8>>;
template class BPlusTree<GenericKey<16>, RID, GenericComparator<16>>;
template class BPlusTree<GenericKey<32>, RID, GenericComparator<32>>;
template class BPlusTree<GenericKey<64>, RID, GenericComparator<64>>;

}  // namespace bustub
