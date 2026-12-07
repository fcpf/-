# 数据库原理实验 · BusTub Projects

本仓库为数据库原理实验课的提交内容，基于 CMU 15-445 BusTub 存储引擎框架，包含两次实验的代码与运行截图。

| 实验 | 内容 | 位置 | 测试结果 |
| --- | --- | --- | --- |
| Project 1 | Buffer Pool Manager（LRU-K 置换、缓冲池管理、可扩展哈希表） | `src/buffer/`、`src/container/hash/` | 3 个测试套件全部 PASS |
| Project 2 | B+Tree Index（页结构、插入删除、范围扫描迭代器、并发控制） | `src/storage/page/`、`src/storage/index/` | insert 3 / delete 2 / concurrent 5 全部 PASS |

---

## Project 1 · Buffer Pool Manager

| 文件 | 说明 |
| --- | --- |
| `src/buffer/lru_k_replacer.cpp`、`src/include/buffer/lru_k_replacer.h` | LRU-K 页面置换策略 |
| `src/buffer/buffer_pool_manager_instance.cpp`、`src/include/buffer/buffer_pool_manager_instance.h` | 缓冲池管理器（换入换出、脏页写回、钉住计数） |
| `src/container/hash/extendible_hash_table.cpp`、`src/include/container/hash/extendible_hash_table.h` | 可扩展哈希表（页表映射） |

官方单元测试结果，三个测试套件全部通过：

![Project 1 单元测试结果](screenshots/01_unit_test_result.png)

| 测试套件 | 结果 | 用例数 |
| --- | --- | --- |
| `LRUKReplacerTest` | PASS | 4 |
| `BufferPoolManagerInstanceTest` | PASS | 13（13/13 cases） |
| `ExtendibleHashTableTest` | PASS | 12 |

---

## Project 2 · B+Tree Index

对应 CMU 15-445 Fall 2022 的 Project 2，包含 Checkpoint 1（单线程 B+ 树）与 Checkpoint 2（迭代器 + 并发）。

| 文件 | 说明 |
| --- | --- |
| `src/storage/page/b_plus_tree_page.cpp` | 页面基类：类型判断、size/max_size、`GetMinSize()` |
| `src/storage/page/b_plus_tree_leaf_page.cpp`、`src/include/storage/page/b_plus_tree_leaf_page.h` | 叶子页：二分查找、有序插入、删除、分裂、借位、合并、叶子链表 |
| `src/storage/page/b_plus_tree_internal_page.cpp`、`src/include/storage/page/b_plus_tree_internal_page.h` | 内部页：忽略 0 号键的孩子查找、`InsertNodeAfter`、分裂、合并 |
| `src/storage/index/b_plus_tree.cpp`、`src/include/storage/index/b_plus_tree.h` | B+ 树主体：点查、插入、删除、分裂向上递归、根节点收缩、latch crabbing |
| `src/storage/index/index_iterator.cpp`、`src/include/storage/index/index_iterator.h` | 索引迭代器：`Begin()/Begin(key)/End()`，范围扫描 |

### 实现要点

- **分裂**：插入后 `size == max_size` 触发，左右各一半；叶子页维护 `next_page_id` 链表。
- **删除**：低于最小占用时先向左右兄弟借，借不到再合并，父页可能继续向上递归；根只剩一个孩子时收缩为新根，全空时置 `root_page_id_ = INVALID_PAGE_ID`。
- **并发**：写操作自根向下持写锁、读操作即取即放，`WLatch/RUnlatch` 与 `UnpinPage` 严格配对，不使用全局锁。根收缩时若目标子页已在持锁路径中，不重复加锁（否则自死锁）。

### 测试结果

运行命令（课程模板用例带 `DISABLED_` 前缀，加参数即可，无需改动测试文件）：

```bash
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc) b_plus_tree_insert_test b_plus_tree_delete_test b_plus_tree_concurrent_test
./test/b_plus_tree_insert_test --gtest_also_run_disabled_tests
./test/b_plus_tree_delete_test --gtest_also_run_disabled_tests
./test/b_plus_tree_concurrent_test --gtest_also_run_disabled_tests
```

| 测试 | 用例数 | 结果 |
| --- | --- | --- |
| `b_plus_tree_insert_test` | 3 | 全部 PASS |
| `b_plus_tree_delete_test` | 2 | 全部 PASS |
| `b_plus_tree_concurrent_test` | 5 | 全部 PASS |

![插入测试](screenshots/01_insert_test.png)

![删除测试](screenshots/02_delete_test.png)

![并发测试](screenshots/03_concurrent_test.png)

---

## 说明

- 本仓库只包含**需要修改的文件**（与 Project 1 的提交方式一致），未包含 BusTub 框架的其余部分；把上述文件放回官方 Fall 2022 源码树对应路径即可编译。
- B+ 树依赖 Project 1 的 BufferPoolManager，两次实验的代码在同一个源码树中可以一起编译。
- Windows + GCC 16 编译 2022 版源码时，`src/include/binder/simplified_token.h` 与 `src/include/common/util/string_util.h` 需补一行 `#include <cstdint>`，与 B+ 树算法无关。
