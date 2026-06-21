#ifndef LIST_LEAF_H
#define LIST_LEAF_H

/*
 * list_leaf.h — LeafData 与一级链表 HwLeafLinkedList（按通道组挂 Leaf）。
 * CMDQ 占用 group 0；1..16 对应业务通道，与 QMU schedule_level1 一致。
 */

#include "systemc.h"
#include "wqm.h"
#include <iostream>
#include <vector>

// Structure for data stored in leaf nodes
struct LeafData {
  sc_dt::sc_uint<16> qid;
  sc_dt::sc_uint<10> vm_id;
  sc_dt::sc_uint<10> vf_id;
  sc_dt::sc_uint<13> leaf_id;
  sc_dt::sc_uint<16> func_id;
  sc_dt::sc_uint<3> up;
  sc_dt::sc_uint<4> qtype;
  bool ctrlq;
  sc_dt::sc_uint<16> cnt;
  bool valid;
  LeafData()
      : qid(0), vm_id(0), vf_id(0), leaf_id(0), func_id(0), up(0), qtype(0),
        ctrlq(false), cnt(0), valid(false) {}
};

// Define data type for the linked list
typedef LeafData data_t;
typedef sc_dt::sc_uint<16> index_t;

// Constants for leaf linked list
const index_t MAX_LEAF_GROUPS =
    17; // 17 groups: 0 for CMDQ, 1-16 for regular channels
const index_t MAX_LEAF_BODY_NODES = 8 * 1024 - 1; // 8K-1 body nodes
const index_t NULL_LEAF_INDEX = 0xFFFF;           // Invalid index marker

// Node status definition
enum NodeLeafStatus {
  NODE_LEAF_FREE = 0, // Free
  NODE_LEAF_USED = 1  // Used
};

// Header structure (per group containing head and tail pointers)
struct LeafHeader {
  index_t head_ptr;         // Points to the first body node in the group's list
  index_t tail_ptr;         // Points to the last body node in the group's list
  sc_dt::sc_uint<32> count; // Number of elements in the list
  bool valid;               // Whether this header group is valid (initialized)

  LeafHeader()
      : head_ptr(NULL_LEAF_INDEX), tail_ptr(NULL_LEAF_INDEX), count(0),
        valid(false) {}
};

// Body node structure
struct LeafBodyNode {
  data_t data;           // Stored data
  index_t next_index;    // Index pointing to the next body node
  NodeLeafStatus status; // Node status (for memory management)

  LeafBodyNode() : next_index(NULL_LEAF_INDEX), status(NODE_LEAF_FREE) {
    // Initialize data members
    data.qid = 0;
    data.vm_id = 0;
    data.vf_id = 0;
    data.leaf_id = 0;
    data.func_id = 0;
    data.up = 0;
    data.qtype = 0;
    data.ctrlq = false;
    data.cnt = 0;
    data.valid = false;
  }
};

// Hardware-oriented leaf linked list manager
class HwLeafLinkedList {
private:
  // Simulated RAM storage areas
  std::vector<LeafHeader> header_ram; // Size: MAX_LEAF_GROUPS
  std::vector<LeafBodyNode> body_ram; // Size: 8K-1

  // Free stack management (for quick allocation of body nodes)
  std::vector<index_t> free_body_stack;

  // Error handling helper function
  void throw_error(const std::string &msg) {
    std::cerr << "[Error] " << msg << std::endl;
    throw std::runtime_error(msg);
  }

  // Internal function: allocate a body node
  index_t allocate_body_node() {
    if (free_body_stack.empty()) {
      std::cerr << "Body RAM exhausted (8K-1 limit reached)!" << std::endl;
      return NULL_LEAF_INDEX;
    }
    index_t idx = free_body_stack.back();
    free_body_stack.pop_back();

    // Initialize node
    body_ram[idx].status = NODE_LEAF_USED;
    body_ram[idx].next_index = NULL_LEAF_INDEX;
    return idx;
  }

  // Internal function: free a body node
  void free_body_node(index_t idx) {
    if (idx >= MAX_LEAF_BODY_NODES)
      return;
    body_ram[idx].status = NODE_LEAF_FREE;
    // Reset data
    body_ram[idx].data.qid = 0;
    body_ram[idx].data.vm_id = 0;
    body_ram[idx].data.vf_id = 0;
    body_ram[idx].data.leaf_id = 0;
    body_ram[idx].data.func_id = 0;
    body_ram[idx].data.up = 0;
    body_ram[idx].data.qtype = 0;
    body_ram[idx].data.ctrlq = false;
    body_ram[idx].data.cnt = 0;
    body_ram[idx].data.valid = false;
    body_ram[idx].next_index = NULL_LEAF_INDEX;
    free_body_stack.push_back(idx);
  }

public:
  // Constructor
  HwLeafLinkedList() {
    // 1. Initialize Header RAM (17 groups)
    header_ram.resize(MAX_LEAF_GROUPS);

    // 2. Initialize Body RAM (8K-1)
    body_ram.resize(MAX_LEAF_BODY_NODES);

    // 3. Initialize free stack (push all body node indices to the stack)
    free_body_stack.reserve(MAX_LEAF_BODY_NODES);
    for (index_t i = 0; i < MAX_LEAF_BODY_NODES; ++i) {
      free_body_stack.push_back(i);
    }
  }

  // ==================== Public interfaces ====================

  /**
   * @brief Initialize (create) a list group
   * @param group_id Group ID (0 ~ MAX_LEAF_GROUPS-1)
   * @return bool Returns true on success
   */
  bool create_group(index_t group_id) {
    if (group_id >= MAX_LEAF_GROUPS) {
      std::cerr << "[Error] Group ID out of range: " << group_id << std::endl;
      return false;
    }

    if (header_ram[group_id].valid) {
      // std::cout << "[Warning] Group " << group_id << " already initialized."
      //           << std::endl;
      return false;
    }

    header_ram[group_id].valid = true;
    header_ram[group_id].count = 0;
    header_ram[group_id].head_ptr = NULL_LEAF_INDEX;
    header_ram[group_id].tail_ptr = NULL_LEAF_INDEX;

    return true;
  }

  /**
   * @brief Destroy list group and free all nodes
   * @param group_id Group ID
   */
  void destroy_group(index_t group_id) {
    if (group_id >= MAX_LEAF_GROUPS)
      return;

    if (!header_ram[group_id].valid)
      return;

    // Traverse the list and free all body nodes
    index_t current = header_ram[group_id].head_ptr;
    while (current != NULL_LEAF_INDEX) {
      index_t next = body_ram[current].next_index;
      free_body_node(current);
      current = next;
    }

    // Clear header state
    header_ram[group_id].valid = false;
    header_ram[group_id].count = 0;
    header_ram[group_id].head_ptr = NULL_LEAF_INDEX;
    header_ram[group_id].tail_ptr = NULL_LEAF_INDEX;
  }

  /**
   * @brief Insert data at the tail of the specified group's list
   * @param group_id Group ID
   * @param data Data to insert
   */
  bool push_back(index_t group_id, data_t data) {
    // Boundary check
    if (group_id >= MAX_LEAF_GROUPS) {
      std::cerr << "Group ID: " << group_id << " out of range for push_back"
                << std::endl;
      return false;
    }

    // Status check
    if (!header_ram[group_id].valid) {
      std::cerr << "Group ID: " << group_id << " not initialized for push_back"
                << std::endl;
      return false;
    }

    // Allocate new node
    index_t new_node_idx = allocate_body_node();
    if (new_node_idx == NULL_LEAF_INDEX) {
      return false;
    }
    body_ram[new_node_idx].data = data;

    // Get current tail node index
    index_t tail_idx = header_ram[group_id].tail_ptr;

    if (tail_idx == NULL_LEAF_INDEX) {
      // List is empty, new node is both head and tail
      header_ram[group_id].head_ptr = new_node_idx;
    } else {
      // List is not empty, link to the current tail node
      body_ram[tail_idx].next_index = new_node_idx;
    }

    // Update tail pointer in header
    header_ram[group_id].tail_ptr = new_node_idx;

    // Increment count
    header_ram[group_id].count++;
    return true;
  }

  /**
   * @brief Pop data from the head of the specified group's list
   * @param group_id Group ID
   * @return data_t Popped data
   */
  data_t pop_front(index_t group_id) {
    data_t ret_data;
    if (group_id >= MAX_LEAF_GROUPS) {
      std::cerr << "Group ID: " << group_id << " out of range for pop_front"
                << std::endl;
      return ret_data;
    }

    if (!header_ram[group_id].valid) {
      std::cerr << "Group ID: " << group_id << " not initialized for pop_front"
                << std::endl;
      return ret_data;
    }

    index_t head_idx = header_ram[group_id].head_ptr;

    if (head_idx == NULL_LEAF_INDEX) {
      std::cout << "[Warning] Pop from empty group " << group_id << std::endl;
      return ret_data;
    }

    // Get data
    ret_data = body_ram[head_idx].data;

    // Get index of next node
    index_t next_idx = body_ram[head_idx].next_index;

    // Free current head node
    free_body_node(head_idx);

    // Update header pointer
    header_ram[group_id].head_ptr = next_idx;

    // If the list is now empty, clear tail pointer
    if (next_idx == NULL_LEAF_INDEX) {
      header_ram[group_id].tail_ptr = NULL_LEAF_INDEX;
    }

    // Decrement count
    header_ram[group_id].count--;

    return ret_data;
  }

  /**
   * @brief Get current length of the specified group's list
   * @param group_id Group ID
   * @return uint32_t Number of elements
   */
  sc_dt::sc_uint<32> get_count(index_t group_id) {
    if (group_id >= MAX_LEAF_GROUPS || !header_ram[group_id].valid)
      return 0;
    return header_ram[group_id].count;
  }

  index_t get_head_ptr(index_t group_id) const {
    if (group_id >= MAX_LEAF_GROUPS || !header_ram[group_id].valid) {
      return NULL_LEAF_INDEX;
    }
    return header_ram[group_id].head_ptr;
  }

  index_t get_tail_ptr(index_t group_id) const {
    if (group_id >= MAX_LEAF_GROUPS || !header_ram[group_id].valid) {
      return NULL_LEAF_INDEX;
    }
    return header_ram[group_id].tail_ptr;
  }

  /**
   * @brief Print list status (for debugging)
   */
  void print_group(index_t group_id) {
    if (group_id >= MAX_LEAF_GROUPS || !header_ram[group_id].valid) {
      std::cout << "Group " << group_id << " is invalid or not initialized."
                << std::endl;
      return;
    }

    std::cout << "Group " << group_id
              << " (Count: " << header_ram[group_id].count << "): ";

    index_t current = header_ram[group_id].head_ptr;
    while (current != NULL_LEAF_INDEX) {
      std::cout << "Node[" << current << "] -> ";
      current = body_ram[current].next_index;
    }
    std::cout << "NULL" << std::endl;
  }
};

// =============================================================================
// list_leaf.h 附录：HwLeafLinkedList 维护要点
// =============================================================================
// LL0 CMDQ 组 0 与普通通道 1..16 分流在 QMU schedule_level1。
// LL1 MAX_LEAF_BODY_NODES — 与 body_ram 向量尺寸一致。
// LL2 LeafHeader — head/tail/count 三元组与 QMU leaf_list_ram 影子对应关系见 QMU 源码。
// LL3 调试 print_group — 大链表时慎用（O(n) 打印）。
// LL4 结束。
// =============================================================================

#endif /* LIST_LEAF_H */
