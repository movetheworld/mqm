#ifndef LIST_Q_H
#define LIST_Q_H

/*
 * list_q.h — QueueData 载荷与二级链表 QLinkList（QID 维）仿真结构。
 * QueueData 在 QMU crs_generation 与 BPS/PPS
 * 之间传递，字段需与门铃/反馈路径一致。
 */

#include "systemc.h"
#include "wqm.h"
#include <iostream>
#include <vector>

#include <systemc.h>
namespace CRC_SPACE {
// Enumeration for CRS status
enum CrsStatus {
  CRS_ON, // Applying for authorization
  CRS_OFF // Stopping authorization
};
} // namespace CRC_SPACE
/*
 * QueueData — QMU ⇄ BPS/PPS 之间传递的门铃/整形载荷（与 DoorbellPayload
 * 互补）。
 * qid/func_id/up/qtype/ctrlq/cnt：门铃语义；vmg_id..leaf_id：调度树解析后的作用域。
 * valid：仿真有效位；crs：QMU crs_generation
 * 输出；leaf_cir_eir..vmg_cir_eir：MUX 选择。 bps_surplus /
 * pps_surplus：字节/令牌盈余快照，用于授权产生器与 CRS 门控。
 */
struct QueueData {
  sc_dt::sc_uint<16> qid;
  sc_dt::sc_uint<10> vmg_id;
  sc_dt::sc_uint<10> vm_id;
  sc_dt::sc_uint<10> vf_id;
  sc_dt::sc_uint<13> leaf_id;
  sc_dt::sc_uint<16> func_id;
  sc_dt::sc_uint<3> up;
  sc_dt::sc_uint<4> qtype;
  bool ctrlq;
  sc_dt::sc_uint<16> cnt;
  bool valid;
  CRC_SPACE::CrsStatus crs;

  uint32_t leaf_cir_eir;
  uint32_t vf_cir_eir;
  uint32_t vm_cir_eir;
  uint32_t vmg_cir_eir;
  uint32_t port_id;
  /** QMU 侧 BPS 授权盈余快照（bps_crbal），供 CRDT 授权产生器与 VMG
   * 门控对齐文档「盈余/确保水线」。 */
  sc_dt::sc_uint<30> bps_surplus;
  /** QMU 侧 PPS 令牌盈余快照，与 pps_crs_fsm_th 关断水线配合做 VMG 侧请求门控。
   */
  sc_dt::sc_uint<32> pps_surplus;
  /** BPS 本次授权下发字节数；0 表示 QMU 侧回退 credit_init_value。 */
  sc_dt::sc_uint<30> bps_grant_bytes;

  // 默认构造函数
  QueueData()
      : qid(0), vmg_id(0), vm_id(0), vf_id(0), leaf_id(0), func_id(0), up(0),
        qtype(0), ctrlq(false), cnt(0), valid(false),
        crs(CRC_SPACE::CrsStatus::CRS_OFF), bps_surplus(0), pps_surplus(0),
        bps_grant_bytes(0) {
    vm_cir_eir = 0;
    vf_cir_eir = 0;
    vmg_cir_eir = 0;
    leaf_cir_eir = 0;
    port_id = 0;
  }

  // 拷贝构造函数
  QueueData(const QueueData &other)
      : qid(other.qid), vmg_id(other.vmg_id), vm_id(other.vm_id),
        vf_id(other.vf_id), leaf_id(other.leaf_id), func_id(other.func_id),
        up(other.up), qtype(other.qtype), ctrlq(other.ctrlq), cnt(other.cnt),
        valid(other.valid) {
    vm_cir_eir = other.vm_cir_eir;
    vf_cir_eir = other.vf_cir_eir;
    vmg_cir_eir = other.vmg_cir_eir;
    leaf_cir_eir = other.leaf_cir_eir;
    crs = other.crs;
    port_id = other.port_id;
    bps_surplus = other.bps_surplus;
    pps_surplus = other.pps_surplus;
    bps_grant_bytes = other.bps_grant_bytes;
  }

  // 赋值运算符
  QueueData &operator=(const QueueData &other) {
    if (this != &other) {
      qid = other.qid;
      vmg_id = other.vmg_id;
      vm_id = other.vm_id;
      vf_id = other.vf_id;
      leaf_id = other.leaf_id;
      func_id = other.func_id;
      up = other.up;
      qtype = other.qtype;
      ctrlq = other.ctrlq;
      cnt = other.cnt;
      valid = other.valid;
      crs = other.crs;
      vm_cir_eir = other.vm_cir_eir;
      vf_cir_eir = other.vf_cir_eir;
      vmg_cir_eir = other.vmg_cir_eir;
      leaf_cir_eir = other.leaf_cir_eir;
      port_id = other.port_id;
      bps_surplus = other.bps_surplus;
      pps_surplus = other.pps_surplus;
      bps_grant_bytes = other.bps_grant_bytes;
    }
    return *this;
  }

  // 相等运算符
  bool operator==(const QueueData &other) const {
    return qid == other.qid && vmg_id == other.vmg_id && vm_id == other.vm_id &&
           vf_id == other.vf_id && leaf_id == other.leaf_id &&
           func_id == other.func_id && up == other.up && qtype == other.qtype &&
           ctrlq == other.ctrlq && cnt == other.cnt && valid == other.valid &&
           crs == other.crs && vm_cir_eir == other.vm_cir_eir &&
           vf_cir_eir == other.vf_cir_eir && vmg_cir_eir == other.vmg_cir_eir &&
           leaf_cir_eir == other.leaf_cir_eir && port_id == other.port_id &&
           bps_surplus == other.bps_surplus &&
           pps_surplus == other.pps_surplus &&
           bps_grant_bytes == other.bps_grant_bytes;
  }

  // 不等运算符
  bool operator!=(const QueueData &other) const { return !(*this == other); }
  friend std::ostream &operator<<(std::ostream &os, const QueueData &p) {
    os << "QueueData(qid=" << p.qid << ", vm_id=" << p.vm_id
       << ", vf_id=" << p.vf_id << ", leaf_id=" << p.leaf_id
       << ", func_id=" << p.func_id << ", up=" << p.up << ", qtype=" << p.qtype
       << ", ctrlq=" << p.ctrlq << ", cnt=" << p.cnt << ", valid=" << p.valid
       << ")";
    return os;
  }
  // 用于sc_trace的函数
  friend void sc_trace(sc_trace_file *tf, const QueueData &v,
                       const std::string &name) {
    sc_trace(tf, v.qid, name + ".qid");
    sc_trace(tf, v.vmg_id, name + ".vmg_id");
    sc_trace(tf, v.vm_id, name + ".vm_id");
    sc_trace(tf, v.vf_id, name + ".vf_id");
    sc_trace(tf, v.leaf_id, name + ".leaf_id");
    sc_trace(tf, v.func_id, name + ".func_id");
    sc_trace(tf, v.up, name + ".up");
    sc_trace(tf, v.qtype, name + ".qtype");
    sc_trace(tf, v.ctrlq, name + ".ctrlq");
    sc_trace(tf, v.cnt, name + ".cnt");
    sc_trace(tf, v.valid, name + ".valid");
  }
};

typedef QueueData data_tq;

typedef sc_dt::sc_uint<16> index_t;

// Constants for queue linked list
const index_t MAX_Q_GROUPS = 8192; // 8K groups for QID management
const index_t MAX_Q_BODY_NODES =
    256 * 1024 + 16 * 1024 - 1;      // 256K+16K-1 body nodes
const index_t NULL_Q_INDEX = 0xFFFF; // Invalid index marker

// Node status definition
enum NodeQStatus {
  NODE_Q_FREE = 0, // Free
  NODE_Q_USED = 1  // Used
};

// Header structure (per group containing head and tail pointers)
struct QHeader {
  index_t head_ptr;         // Points to the first body node in the group's list
  index_t tail_ptr;         // Points to the last body node in the group's list
  sc_dt::sc_uint<32> count; // Number of elements in the list
  bool valid;               // Whether this header group is valid (initialized)

  QHeader()
      : head_ptr(NULL_Q_INDEX), tail_ptr(NULL_Q_INDEX), count(0), valid(false) {
  }
};

// Body node structure
struct QBodyNode {
  data_tq data;       // Stored data
  index_t next_index; // Index pointing to the next body node
  NodeQStatus status; // Node status (for memory management)

  QBodyNode() : next_index(NULL_Q_INDEX), status(NODE_Q_FREE) {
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

// Hardware-oriented queue linked list manager
class QLinkList {
private:
  // Simulated RAM storage areas
  std::vector<QHeader> header_ram; // Size: MAX_Q_GROUPS
  std::vector<QBodyNode> body_ram; // Size: 256K+16K-1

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
      std::cerr << "Body RAM exhausted (" << MAX_Q_BODY_NODES
                << " limit reached)!" << std::endl;
      return NULL_Q_INDEX;
    }
    index_t idx = free_body_stack.back();
    free_body_stack.pop_back();

    // Initialize node
    body_ram[idx].status = NODE_Q_USED;
    body_ram[idx].next_index = NULL_Q_INDEX;
    return idx;
  }

  // Internal function: free a body node
  void free_body_node(index_t idx) {
    if (idx >= MAX_Q_BODY_NODES)
      return;
    body_ram[idx].status = NODE_Q_FREE;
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
    body_ram[idx].next_index = NULL_Q_INDEX;
    free_body_stack.push_back(idx);
  }

public:
  // Constructor
  QLinkList() {
    // 1. Initialize Header RAM (8K groups)
    header_ram.resize(MAX_Q_GROUPS);

    // 2. Initialize Body RAM (256K+16K-1)
    body_ram.resize(MAX_Q_BODY_NODES);

    // 3. Initialize free stack (push all body node indices to the stack)
    free_body_stack.reserve(MAX_Q_BODY_NODES);
    for (index_t i = 0; i < MAX_Q_BODY_NODES; ++i) {
      free_body_stack.push_back(i);
    }
  }

  // ==================== Public interfaces ====================

  /**
   * @brief Initialize (create) a list group
   * @param group_id Group ID (0 ~ MAX_Q_GROUPS-1)
   * @return bool Returns true on success
   */
  bool create_group(index_t group_id) {
    if (group_id >= MAX_Q_GROUPS) {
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
    header_ram[group_id].head_ptr = NULL_Q_INDEX;
    header_ram[group_id].tail_ptr = NULL_Q_INDEX;

    return true;
  }

  /**
   * @brief Destroy list group and free all nodes
   * @param group_id Group ID
   */
  void destroy_group(index_t group_id) {
    if (group_id >= MAX_Q_GROUPS)
      return;

    if (!header_ram[group_id].valid)
      return;

    // Traverse the list and free all body nodes
    index_t current = header_ram[group_id].head_ptr;
    while (current != NULL_Q_INDEX) {
      index_t next = body_ram[current].next_index;
      free_body_node(current);
      current = next;
    }

    // Clear header state
    header_ram[group_id].valid = false;
    header_ram[group_id].count = 0;
    header_ram[group_id].head_ptr = NULL_Q_INDEX;
    header_ram[group_id].tail_ptr = NULL_Q_INDEX;
  }

  /**
   * @brief Insert data at the tail of the specified group's list
   * @param group_id Group ID
   * @param data Data to insert
   */
  bool push_back(index_t group_id, data_tq data) {
    // Boundary check
    if (group_id >= MAX_Q_GROUPS) {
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
    if (new_node_idx == NULL_Q_INDEX) {
      return false;
    }
    body_ram[new_node_idx].data = data;

    // Get current tail node index
    index_t tail_idx = header_ram[group_id].tail_ptr;

    if (tail_idx == NULL_Q_INDEX) {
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

  /** 读队首但不弹出（二级链表按 leaf 读 head 时使用）。 */
  data_tq peek_front(index_t group_id) {
    data_tq ret_data;
    if (group_id >= MAX_Q_GROUPS || !header_ram[group_id].valid)
      return ret_data;
    const index_t head_idx = header_ram[group_id].head_ptr;
    if (head_idx == NULL_Q_INDEX)
      return ret_data;
    return body_ram[head_idx].data;
  }

  /**
   * @brief Pop data from the head of the specified group's list
   * @param group_id Group ID
   * @return data_tq Popped data
   */
  data_tq pop_front(index_t group_id) {
    data_tq ret_data;
    if (group_id >= MAX_Q_GROUPS) {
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

    if (head_idx == NULL_Q_INDEX) {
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
    if (next_idx == NULL_Q_INDEX) {
      header_ram[group_id].tail_ptr = NULL_Q_INDEX;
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
    if (group_id >= MAX_Q_GROUPS || !header_ram[group_id].valid)
      return 0;
    return header_ram[group_id].count;
  }

  index_t get_head_ptr(index_t group_id) const {
    if (group_id >= MAX_Q_GROUPS || !header_ram[group_id].valid) {
      return NULL_Q_INDEX;
    }
    return header_ram[group_id].head_ptr;
  }

  index_t get_tail_ptr(index_t group_id) const {
    if (group_id >= MAX_Q_GROUPS || !header_ram[group_id].valid) {
      return NULL_Q_INDEX;
    }
    return header_ram[group_id].tail_ptr;
  }

  /**
   * @brief Print list status (for debugging)
   */
  void print_group(index_t group_id) {
    if (group_id >= MAX_Q_GROUPS || !header_ram[group_id].valid) {
      std::cout << "Group " << group_id << " is invalid or not initialized."
                << std::endl;
      return;
    }

    std::cout << "Group " << group_id
              << " (Count: " << header_ram[group_id].count << "): ";

    index_t current = header_ram[group_id].head_ptr;
    while (current != NULL_Q_INDEX) {
      std::cout << "Node[" << current << "] -> ";
      current = body_ram[current].next_index;
    }
    std::cout << "NULL" << std::endl;
  }
};

// =============================================================================
// list_q.h 附录：QLinkList 与队列组常量导览
// =============================================================================
// LQ0 MAX_Q_GROUPS / body/header RAM 与 QMU queue_list_* 对应。
// LQ1 NULL_Q_INDEX — 链表哨兵 0xFFFF。
// LQ2 enqueue/dequeue — 二级链表维护入口，调用方需持锁（仿真单线程无锁）。
// LQ3 print_group — 仅调试打印，非综合路径。
// LQ4 QueueData — 见结构体上方块注释；与 DoorbellPayload 字段勿混用。
// LQ5 CRC_SPACE::CrsStatus — BPS/PPS crs 三态扩展时由此枚举增广。
// LQ6 结束。
// =============================================================================

#endif /* LIST_Q_H */
