// See LICENSE for license details.
// Exact CVA6, Rocket RoCC, vendor HLS and complete Ara sources/ABIs.
// These records assert combinational paths; they never replace the RTL.
#ifndef GOLDENGATE_KNOWNEXTERNALMODULEDEPENDENCIES_H
#define GOLDENGATE_KNOWNEXTERNALMODULEDEPENDENCIES_H
#include "llvm/ADT/StringRef.h"
namespace goldengate::detail {
inline constexpr llvm::StringLiteral externalModuleDependencyCatalog = R"ggjson(
{
  "schema": 1,
  "modules": [
    {
      "defname": "CVA6CoreBlackbox",
      "source_sha256": "42023992693388b3d42e698403c8962ed87929859beedb4b4a3c73c3c6193852",
      "ports": [
        {
          "name": "clk_i",
          "direction": "input",
          "type": "Clock",
          "width": 1
        },
        {
          "name": "rst_ni",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "boot_addr_i",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "hart_id_i",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "irq_i",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "ipi_i",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "time_irq_i",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "debug_req_i",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "trace_o",
          "direction": "output",
          "type": "UInt",
          "width": 368
        },
        {
          "name": "axi_resp_i_aw_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_aw_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_aw_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_aw_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_atop",
          "direction": "output",
          "type": "UInt",
          "width": 6
        },
        {
          "name": "axi_req_o_aw_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_w_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_data",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_w_bits_strb",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_w_bits_last",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_ar_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_ar_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_ar_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_ar_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_b_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_b_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_b_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_r_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_r_bits_data",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_resp_i_r_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_r_bits_last",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        }
      ],
      "parameters": [
        {
          "name": "AXI_ADDRESS_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_DATA_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_ID_WIDTH",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_USER_WIDTH",
          "value": "1",
          "firrtl_type": "ui32"
        },
        {
          "name": "BHT_ENTRIES",
          "value": "16",
          "firrtl_type": "ui32"
        },
        {
          "name": "BTB_ENTRIES",
          "value": "16",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_BASE_0",
          "value": "2147487872",
          "firrtl_type": "ui40"
        },
        {
          "name": "CACHE_REG_BASE_1",
          "value": "2147483648",
          "firrtl_type": "ui40"
        },
        {
          "name": "CACHE_REG_BASE_2",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_BASE_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_BASE_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_CNT",
          "value": "5",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_0",
          "value": "268431232",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_1",
          "value": "4096",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_2",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "DEBUG_BASE",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_0",
          "value": "2147483648",
          "firrtl_type": "ui40"
        },
        {
          "name": "EXEC_REG_BASE_1",
          "value": "65536",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_2",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_CNT",
          "value": "5",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_0",
          "value": "268435456",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_1",
          "value": "65536",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_2",
          "value": "4096",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "PMP_ENTRIES",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "RAS_ENTRIES",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "TRACEPORT_SZ",
          "value": "368",
          "firrtl_type": "ui32"
        },
        {
          "name": "XLEN",
          "value": "64",
          "firrtl_type": "ui32"
        }
      ],
      "outputs": [
        {
          "port": "trace_o",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "clk_i"
              ]
            },
            {
              "lo": 1,
              "width": 76,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 77,
              "width": 1,
              "inputs": []
            },
            {
              "lo": 78,
              "width": 42,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 120,
              "width": 64,
              "inputs": []
            },
            {
              "lo": 184,
              "width": 1,
              "inputs": [
                "clk_i"
              ]
            },
            {
              "lo": 185,
              "width": 76,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 261,
              "width": 1,
              "inputs": []
            },
            {
              "lo": 262,
              "width": 42,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 304,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "axi_resp_i_w_ready",
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_atop",
          "ranges": [
            {
              "lo": 0,
              "width": 6,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_data",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_strb",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_last",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "axi_resp_i_w_ready",
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_b_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_r_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "axi_resp_i_ar_ready",
                "axi_resp_i_aw_ready",
                "axi_resp_i_r_bits_id",
                "axi_resp_i_r_valid",
                "axi_resp_i_w_ready",
                "rst_ni"
              ]
            }
          ]
        }
      ]
    },
    {
      "defname": "CVA6CoreBlackbox",
      "source_sha256": "42023992693388b3d42e698403c8962ed87929859beedb4b4a3c73c3c6193852",
      "ports": [
        {
          "name": "clk_i",
          "direction": "input",
          "type": "Clock",
          "width": 1
        },
        {
          "name": "rst_ni",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "boot_addr_i",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "hart_id_i",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "irq_i",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "ipi_i",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "time_irq_i",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "debug_req_i",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "trace_o",
          "direction": "output",
          "type": "UInt",
          "width": 368
        },
        {
          "name": "axi_resp_i_aw_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_aw_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_aw_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_aw_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_atop",
          "direction": "output",
          "type": "UInt",
          "width": 6
        },
        {
          "name": "axi_req_o_aw_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_w_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_data",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_w_bits_strb",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_w_bits_last",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_ar_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_ar_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_ar_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_ar_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_b_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_b_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_b_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_r_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_r_bits_data",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_resp_i_r_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_r_bits_last",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        }
      ],
      "parameters": [
        {
          "name": "AXI_ADDRESS_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_DATA_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_ID_WIDTH",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_USER_WIDTH",
          "value": "1",
          "firrtl_type": "ui32"
        },
        {
          "name": "BHT_ENTRIES",
          "value": "16",
          "firrtl_type": "ui32"
        },
        {
          "name": "BTB_ENTRIES",
          "value": "16",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_BASE_0",
          "value": "2147487872",
          "firrtl_type": "ui40"
        },
        {
          "name": "CACHE_REG_BASE_1",
          "value": "2147483648",
          "firrtl_type": "ui40"
        },
        {
          "name": "CACHE_REG_BASE_2",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_BASE_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_BASE_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_CNT",
          "value": "5",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_0",
          "value": "17179864960",
          "firrtl_type": "ui44"
        },
        {
          "name": "CACHE_REG_SZ_1",
          "value": "4096",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_2",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "CACHE_REG_SZ_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "DEBUG_BASE",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_0",
          "value": "2147483648",
          "firrtl_type": "ui40"
        },
        {
          "name": "EXEC_REG_BASE_1",
          "value": "65536",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_2",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_BASE_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_CNT",
          "value": "5",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_0",
          "value": "17179869184",
          "firrtl_type": "ui44"
        },
        {
          "name": "EXEC_REG_SZ_1",
          "value": "65536",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_2",
          "value": "4096",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_3",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "EXEC_REG_SZ_4",
          "value": "0",
          "firrtl_type": "ui32"
        },
        {
          "name": "PMP_ENTRIES",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "RAS_ENTRIES",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "TRACEPORT_SZ",
          "value": "368",
          "firrtl_type": "ui32"
        },
        {
          "name": "XLEN",
          "value": "64",
          "firrtl_type": "ui32"
        }
      ],
      "outputs": [
        {
          "port": "trace_o",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "clk_i"
              ]
            },
            {
              "lo": 1,
              "width": 76,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 77,
              "width": 1,
              "inputs": []
            },
            {
              "lo": 78,
              "width": 42,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 120,
              "width": 64,
              "inputs": []
            },
            {
              "lo": 184,
              "width": 1,
              "inputs": [
                "clk_i"
              ]
            },
            {
              "lo": 185,
              "width": 76,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 261,
              "width": 1,
              "inputs": []
            },
            {
              "lo": 262,
              "width": 42,
              "inputs": [
                "rst_ni"
              ]
            },
            {
              "lo": 304,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "axi_resp_i_w_ready",
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_atop",
          "ranges": [
            {
              "lo": 0,
              "width": 6,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_data",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_strb",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_last",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "axi_resp_i_w_ready",
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_b_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "rst_ni"
              ]
            }
          ]
        },
        {
          "port": "axi_req_o_r_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "axi_resp_i_ar_ready",
                "axi_resp_i_aw_ready",
                "axi_resp_i_r_bits_id",
                "axi_resp_i_r_valid",
                "axi_resp_i_w_ready",
                "rst_ni"
              ]
            }
          ]
        }
      ]
    },
    {
      "defname": "RoccBlackBox",
      "source_sha256": "1af097895fd88442fb82447864af802e26e8962870c2d10005dbd5cd584ecda7",
      "ports": [
        {
          "name": "clock",
          "direction": "input",
          "type": "Clock",
          "width": 1
        },
        {
          "name": "reset",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_inst_funct",
          "direction": "input",
          "type": "UInt",
          "width": 7
        },
        {
          "name": "rocc_cmd_bits_inst_rs2",
          "direction": "input",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "rocc_cmd_bits_inst_rs1",
          "direction": "input",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "rocc_cmd_bits_inst_xd",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_inst_xs1",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_inst_xs2",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_inst_rd",
          "direction": "input",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "rocc_cmd_bits_inst_opcode",
          "direction": "input",
          "type": "UInt",
          "width": 7
        },
        {
          "name": "rocc_cmd_bits_rs1",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_cmd_bits_rs2",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_cmd_bits_status_debug",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_cease",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_wfi",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_isa",
          "direction": "input",
          "type": "UInt",
          "width": 32
        },
        {
          "name": "rocc_cmd_bits_status_dprv",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_dv",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_prv",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_v",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_sd",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_zero2",
          "direction": "input",
          "type": "UInt",
          "width": 23
        },
        {
          "name": "rocc_cmd_bits_status_mpv",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_gva",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_mbe",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_sbe",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_sxl",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_uxl",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_sd_rv32",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_zero1",
          "direction": "input",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "rocc_cmd_bits_status_tsr",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_tw",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_tvm",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_mxr",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_sum",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_mprv",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_xs",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_fs",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_mpp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_vs",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_cmd_bits_status_spp",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_mpie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_ube",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_spie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_upie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_mie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_hie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_sie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_cmd_bits_status_uie",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_resp_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_resp_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_resp_bits_rd",
          "direction": "output",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "rocc_resp_bits_data",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_req_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 40
        },
        {
          "name": "rocc_mem_req_bits_tag",
          "direction": "output",
          "type": "UInt",
          "width": 9
        },
        {
          "name": "rocc_mem_req_bits_cmd",
          "direction": "output",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "rocc_mem_req_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_mem_req_bits_signed",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_dprv",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_mem_req_bits_dv",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_phys",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_no_resp",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_no_alloc",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_no_xcpt",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_req_bits_data",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_req_bits_mask",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "rocc_mem_s1_kill",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s1_data_data",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_s1_data_mask",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "rocc_mem_s2_nack",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_nack_cause_raw",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_kill",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_uncached",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_paddr",
          "direction": "input",
          "type": "UInt",
          "width": 32
        },
        {
          "name": "rocc_mem_resp_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_resp_bits_addr",
          "direction": "input",
          "type": "UInt",
          "width": 40
        },
        {
          "name": "rocc_mem_resp_bits_tag",
          "direction": "input",
          "type": "UInt",
          "width": 9
        },
        {
          "name": "rocc_mem_resp_bits_cmd",
          "direction": "input",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "rocc_mem_resp_bits_size",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_mem_resp_bits_signed",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_resp_bits_dprv",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_mem_resp_bits_dv",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_resp_bits_data",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_resp_bits_mask",
          "direction": "input",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "rocc_mem_resp_bits_replay",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_resp_bits_has_data",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_resp_bits_data_word_bypass",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_resp_bits_data_raw",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_resp_bits_store_data",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "rocc_mem_replay_next",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_ma_ld",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_ma_st",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_pf_ld",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_pf_st",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_gf_ld",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_gf_st",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_ae_ld",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_xcpt_ae_st",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_s2_gpa",
          "direction": "input",
          "type": "UInt",
          "width": 40
        },
        {
          "name": "rocc_mem_s2_gpa_is_pte",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_ordered",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_store_pending",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_acquire",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_release",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_grant",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_tlbMiss",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_blocked",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_canAcceptStoreThenLoad",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_canAcceptStoreThenRMW",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_canAcceptLoadThenLoad",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_storeBufferEmptyAfterLoad",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_perf_storeBufferEmptyAfterStore",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_keep_clock_enabled",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_mem_clock_enabled",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_busy",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_interrupt",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_exception",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_ldst",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_wen",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_ren1",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_ren2",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_ren3",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_swap12",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_swap23",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_typeTagIn",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_fpu_req_bits_typeTagOut",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_fpu_req_bits_fromint",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_toint",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_fastpipe",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_fma",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_div",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_sqrt",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_wflags",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_vec",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_req_bits_rm",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "rocc_fpu_req_bits_fmaCmd",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_fpu_req_bits_typ",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_fpu_req_bits_fmt",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "rocc_fpu_req_bits_in1",
          "direction": "output",
          "type": "UInt",
          "width": 65
        },
        {
          "name": "rocc_fpu_req_bits_in2",
          "direction": "output",
          "type": "UInt",
          "width": 65
        },
        {
          "name": "rocc_fpu_req_bits_in3",
          "direction": "output",
          "type": "UInt",
          "width": 65
        },
        {
          "name": "rocc_fpu_resp_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_resp_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "rocc_fpu_resp_bits_data",
          "direction": "input",
          "type": "UInt",
          "width": 65
        },
        {
          "name": "rocc_fpu_resp_bits_exc",
          "direction": "input",
          "type": "UInt",
          "width": 5
        }
      ],
      "parameters": [
        {
          "name": "FPConstants_FLAGS_SZ",
          "firrtl_type": "ui32",
          "value": "5"
        },
        {
          "name": "FPConstants_RM_SZ",
          "firrtl_type": "ui32",
          "value": "3"
        },
        {
          "name": "M_SZ",
          "firrtl_type": "ui32",
          "value": "5"
        },
        {
          "name": "PRV_SZ",
          "firrtl_type": "ui32",
          "value": "2"
        },
        {
          "name": "coreDataBits",
          "firrtl_type": "ui32",
          "value": "64"
        },
        {
          "name": "coreDataBytes",
          "firrtl_type": "ui32",
          "value": "8"
        },
        {
          "name": "coreMaxAddrBits",
          "firrtl_type": "ui32",
          "value": "40"
        },
        {
          "name": "dcacheReqTagBits",
          "firrtl_type": "ui32",
          "value": "9"
        },
        {
          "name": "fLen",
          "firrtl_type": "ui32",
          "value": "64"
        },
        {
          "name": "mem_req_bits_size_width",
          "firrtl_type": "ui32",
          "value": "2"
        },
        {
          "name": "paddrBits",
          "firrtl_type": "ui32",
          "value": "32"
        },
        {
          "name": "vaddrBitsExtended",
          "firrtl_type": "ui32",
          "value": "40"
        },
        {
          "name": "xLen",
          "firrtl_type": "ui32",
          "value": "64"
        }
      ],
      "outputs": [
        {
          "port": "rocc_cmd_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_resp_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_resp_bits_rd",
          "ranges": [
            {
              "lo": 0,
              "width": 5,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_resp_bits_data",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 40,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_tag",
          "ranges": [
            {
              "lo": 0,
              "width": 9,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_cmd",
          "ranges": [
            {
              "lo": 0,
              "width": 5,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_signed",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_dprv",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_dv",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_phys",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_no_resp",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_no_alloc",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_no_xcpt",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_data",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_req_bits_mask",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_s1_kill",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_s1_data_data",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_s1_data_mask",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_s2_kill",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_mem_keep_clock_enabled",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_busy",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_interrupt",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_ldst",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_wen",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_ren1",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_ren2",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_ren3",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_swap12",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_swap23",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_typeTagIn",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_typeTagOut",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_fromint",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_toint",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_fastpipe",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_fma",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_div",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_sqrt",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_wflags",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_vec",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_rm",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_fmaCmd",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_typ",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_fmt",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_in1",
          "ranges": [
            {
              "lo": 0,
              "width": 65,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_in2",
          "ranges": [
            {
              "lo": 0,
              "width": 65,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_req_bits_in3",
          "ranges": [
            {
              "lo": 0,
              "width": 65,
              "inputs": []
            }
          ]
        },
        {
          "port": "rocc_fpu_resp_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        }
      ]
    },
    {
      "defname": "HLSGCDAccelBlackBox",
      "source_sha256": "a4db59f7f48acbf31d2596a258362ffb30d0533b778143f0d07569049da03271",
      "source_files": [
        {
          "name": "HLSGCDAccelBlackBox.v",
          "sha256": "8fbe42c0b764578f6178501ce2c71a0e2acba3a37111d1983dfb6d4e83616fe4"
        },
        {
          "name": "HLSGCDAccelBlackBox_flow_control_loop_pipe.v",
          "sha256": "854578bc0447e820fc5b27fac194b253d13513bdb5156a0bac4f85199262dbf2"
        }
      ],
      "ports": [
        {
          "name": "ap_clk",
          "direction": "input",
          "type": "Clock",
          "width": 1
        },
        {
          "name": "ap_rst",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "ap_start",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "ap_done",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "ap_idle",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "ap_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "x",
          "direction": "input",
          "type": "UInt",
          "width": 32
        },
        {
          "name": "y",
          "direction": "input",
          "type": "UInt",
          "width": 32
        },
        {
          "name": "ap_return",
          "direction": "output",
          "type": "UInt",
          "width": 32
        }
      ],
      "parameters": [],
      "outputs": [
        {
          "port": "ap_done",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "ap_start",
                "y"
              ]
            }
          ]
        },
        {
          "port": "ap_idle",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "ap_start"
              ]
            }
          ]
        },
        {
          "port": "ap_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "ap_start",
                "y"
              ]
            }
          ]
        },
        {
          "port": "ap_return",
          "ranges": [
            {
              "lo": 0,
              "width": 32,
              "inputs": [
                "x"
              ]
            }
          ]
        }
      ]
    },
    {
      "defname": "AraBlackbox",
      "source_sha256": "a82324170c2b8bf739273820531cbe7d53a8451a387b5c9f8345cee8717316ab",
      "ports": [
        {
          "name": "clk_i",
          "direction": "input",
          "type": "Clock",
          "width": 1
        },
        {
          "name": "rst_ni",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_aw_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_aw_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_aw_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_aw_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_atop",
          "direction": "output",
          "type": "UInt",
          "width": 6
        },
        {
          "name": "axi_req_o_aw_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_w_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_data",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_w_bits_strb",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_w_bits_last",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_ar_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_ar_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_ar_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_ar_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_b_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_b_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_b_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_r_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_r_bits_data",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_resp_i_r_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_r_bits_last",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_req_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_resp_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_insn",
          "direction": "input",
          "type": "UInt",
          "width": 32
        },
        {
          "name": "req_rs1",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "req_rs2",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "req_frm",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "req_trans_id",
          "direction": "input",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "req_store_pending",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_acc_cons_en",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_inval_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_req_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_resp_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_result",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "resp_trans_id",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "resp_store_pending",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_store_complete",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_load_complete",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_fflags",
          "direction": "output",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "resp_fflags_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_inval_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_inval_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        }
      ],
      "parameters": [
        {
          "name": "AXI_ADDR_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_DATA_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_ID_WIDTH",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_USER_WIDTH",
          "value": "1",
          "firrtl_type": "ui32"
        },
        {
          "name": "NLANES",
          "value": "2",
          "firrtl_type": "ui32"
        },
        {
          "name": "TRANS_ID_WIDTH",
          "value": "3",
          "firrtl_type": "ui32"
        },
        {
          "name": "VLEN",
          "value": "4096",
          "firrtl_type": "ui32"
        }
      ],
      "outputs": [
        {
          "port": "axi_req_o_aw_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_atop",
          "ranges": [
            {
              "lo": 0,
              "width": 6,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_data",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_strb",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_last",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_b_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_r_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "resp_req_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_resp_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_result",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_trans_id",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_store_pending",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_store_complete",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_load_complete",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_fflags",
          "ranges": [
            {
              "lo": 0,
              "width": 5,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_fflags_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_inval_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_inval_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        }
      ]
    },
    {
      "defname": "AraBlackbox",
      "source_sha256": "a82324170c2b8bf739273820531cbe7d53a8451a387b5c9f8345cee8717316ab",
      "ports": [
        {
          "name": "clk_i",
          "direction": "input",
          "type": "Clock",
          "width": 1
        },
        {
          "name": "rst_ni",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_aw_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_aw_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_aw_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_aw_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_aw_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_aw_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_aw_bits_atop",
          "direction": "output",
          "type": "UInt",
          "width": 6
        },
        {
          "name": "axi_req_o_aw_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_w_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_data",
          "direction": "output",
          "type": "UInt",
          "width": 128
        },
        {
          "name": "axi_req_o_w_bits_strb",
          "direction": "output",
          "type": "UInt",
          "width": 16
        },
        {
          "name": "axi_req_o_w_bits_last",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_w_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_ar_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_id",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "axi_req_o_ar_bits_len",
          "direction": "output",
          "type": "UInt",
          "width": 8
        },
        {
          "name": "axi_req_o_ar_bits_size",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_burst",
          "direction": "output",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_req_o_ar_bits_lock",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_ar_bits_cache",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_prot",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "axi_req_o_ar_bits_qos",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_region",
          "direction": "output",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_req_o_ar_bits_user",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_b_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_b_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_b_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_b_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_req_o_r_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_id",
          "direction": "input",
          "type": "UInt",
          "width": 4
        },
        {
          "name": "axi_resp_i_r_bits_data",
          "direction": "input",
          "type": "UInt",
          "width": 128
        },
        {
          "name": "axi_resp_i_r_bits_resp",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "axi_resp_i_r_bits_last",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "axi_resp_i_r_bits_user",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_req_valid",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_resp_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_insn",
          "direction": "input",
          "type": "UInt",
          "width": 32
        },
        {
          "name": "req_rs1",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "req_rs2",
          "direction": "input",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "req_frm",
          "direction": "input",
          "type": "UInt",
          "width": 2
        },
        {
          "name": "req_trans_id",
          "direction": "input",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "req_store_pending",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_acc_cons_en",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "req_inval_ready",
          "direction": "input",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_req_ready",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_resp_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_result",
          "direction": "output",
          "type": "UInt",
          "width": 64
        },
        {
          "name": "resp_trans_id",
          "direction": "output",
          "type": "UInt",
          "width": 3
        },
        {
          "name": "resp_store_pending",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_store_complete",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_load_complete",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_fflags",
          "direction": "output",
          "type": "UInt",
          "width": 5
        },
        {
          "name": "resp_fflags_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_inval_valid",
          "direction": "output",
          "type": "UInt",
          "width": 1
        },
        {
          "name": "resp_inval_addr",
          "direction": "output",
          "type": "UInt",
          "width": 64
        }
      ],
      "parameters": [
        {
          "name": "AXI_ADDR_WIDTH",
          "value": "64",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_DATA_WIDTH",
          "value": "128",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_ID_WIDTH",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "AXI_USER_WIDTH",
          "value": "1",
          "firrtl_type": "ui32"
        },
        {
          "name": "NLANES",
          "value": "4",
          "firrtl_type": "ui32"
        },
        {
          "name": "TRANS_ID_WIDTH",
          "value": "3",
          "firrtl_type": "ui32"
        },
        {
          "name": "VLEN",
          "value": "8192",
          "firrtl_type": "ui32"
        }
      ],
      "outputs": [
        {
          "port": "axi_req_o_aw_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_atop",
          "ranges": [
            {
              "lo": 0,
              "width": 6,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_aw_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_data",
          "ranges": [
            {
              "lo": 0,
              "width": 128,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_strb",
          "ranges": [
            {
              "lo": 0,
              "width": 16,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_last",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_w_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_id",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_len",
          "ranges": [
            {
              "lo": 0,
              "width": 8,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_size",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_burst",
          "ranges": [
            {
              "lo": 0,
              "width": 2,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_lock",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_cache",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_prot",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_qos",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_region",
          "ranges": [
            {
              "lo": 0,
              "width": 4,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_ar_bits_user",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_b_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "axi_req_o_r_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": []
            }
          ]
        },
        {
          "port": "resp_req_ready",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_resp_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_result",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_trans_id",
          "ranges": [
            {
              "lo": 0,
              "width": 3,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_store_pending",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_store_complete",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_load_complete",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_fflags",
          "ranges": [
            {
              "lo": 0,
              "width": 5,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_fflags_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_inval_valid",
          "ranges": [
            {
              "lo": 0,
              "width": 1,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        },
        {
          "port": "resp_inval_addr",
          "ranges": [
            {
              "lo": 0,
              "width": 64,
              "inputs": [
                "req_acc_cons_en",
                "req_frm",
                "req_insn",
                "req_inval_ready",
                "req_req_valid",
                "req_resp_ready",
                "req_rs1",
                "req_rs2",
                "req_store_pending",
                "req_trans_id"
              ]
            }
          ]
        }
      ]
    }
  ]
}
)ggjson";
} // namespace goldengate::detail
#endif
