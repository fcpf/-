# 数据库系统实验 — BusTub Project 1（Buffer Pool Manager）

本仓库为数据库原理实验课 Project 1 的提交内容，基于 CMU 15-445 的 BusTub 存储引擎框架，完成 **Buffer Pool Manager** 相关的三个核心组件。

## 提交内容

| 目录 / 文件 | 说明 |
| --- | --- |
| `src/buffer/lru_k_replacer.cpp` | LRU-K 页面置换策略实现 |
| `src/include/buffer/lru_k_replacer.h` | LRU-K 头文件（接口与私有成员） |
| `src/buffer/buffer_pool_manager_instance.cpp` | 缓冲池管理器实现（页面换入换出、脏页写回、钉住计数） |
| `src/include/buffer/buffer_pool_manager_instance.h` | 缓冲池管理器头文件 |
| `src/container/hash/extendible_hash_table.cpp` | 可扩展哈希表实现（用于页表映射） |
| `src/include/container/hash/extendible_hash_table.h` | 可扩展哈希表头文件 |
| `screenshots/` | 运行截图 |

## 运行截图

官方单元测试（Official Unit Tests）运行结果，三个测试套件全部通过：

![Project 1 单元测试结果](screenshots/01_unit_test_result.png)

| 测试套件 | 结果 | 用例数 |
| --- | --- | --- |
| `LRUKReplacerTest` | PASS | 4 |
| `BufferPoolManagerInstanceTest` | PASS | 13（13/13 cases） |
| `ExtendibleHashTableTest` | PASS | 12 |

## 实现要点

- **LRU-K Replacer**：为每个帧维护最近 k 次访问的时间戳；访问次数不足 k 次的帧按 `+inf` 处理并用经典 LRU 规则挑选淘汰帧；支持 `Evict`、`RecordAccess`、`SetEvictable`、`Remove` 等接口，内部加锁保证线程安全。
- **Buffer Pool Manager**：`FetchPage` / `NewPage` / `UnpinPage` / `FlushPage` / `DeletePage` 全流程；页表使用可扩展哈希表；淘汰时通过 LRU-K 选择牺牲页，脏页先写回磁盘再复用帧。
- **Extendible Hash Table**：目录全局深度 `global_depth` 与桶局部深度 `local_depth` 联动扩容 / 收缩，桶分裂与合并时正确 rehash，并发访问使用锁保护。

## 构建与测试

代码置于 BusTub 源码树对应路径下，使用课程提供的 CMake 构建后运行官方测试：

```bash
mkdir build && cd build
cmake -DCMAKE_BUILD_TYPE=Debug ..
make -j$(nproc) buffer_pool_manager_test lru_k_replacer_test extendible_hash_table_test
./test/buffer_pool_manager_test
./test/lru_k_replacer_test
./test/extendible_hash_table_test
```
