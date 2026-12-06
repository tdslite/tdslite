/**
 * _________________________________________________
 * TDS 7.1 conformance harness: protocol constants
 *
 * Transcribed from [MS-TDS] v20221220 (revision 33.0,
 * extras/docs/ms-tds-r33.0.pdf), NOT from tdslite's
 * headers: the harness must not share the code under
 * test's mistakes. Each group cites its section.
 *
 * @file   tds71_spec.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_TDS71_SPEC_HPP
#define TDSL_CONFORMANCE_TDS71_SPEC_HPP

#include <cstdint>

namespace tds71 {

    // --------------------------------------------------------------------------------
    // 2.2.6.4 LOGIN7 TDSVersion / 2.2.7.14 LOGINACK TDSVersion
    // --------------------------------------------------------------------------------

    // TDS 7.1 Revision 1 (SQL Server 2000 SP1), as the client sends it in
    // LOGIN7: the bytes 01 00 00 71 (a little-endian DWORD 0x71000001).
    constexpr std::uint32_t k_login7_version_71_rev1 = 0x71000001;
    // TDS 7.1 (SQL Server 2000), LOGIN7 bytes 00 00 00 71
    constexpr std::uint32_t k_login7_version_71      = 0x71000000;
    // The server's LOGINACK TDSVersion for 7.1 Rev 1: bytes 71 00 00 01
    constexpr std::uint8_t k_loginack_version_71_rev1 [4] = {0x71, 0x00, 0x00, 0x01};
    // ... and for 7.1: bytes 07 01 00 00
    constexpr std::uint8_t k_loginack_version_71 [4]      = {0x07, 0x01, 0x00, 0x00};

    // --------------------------------------------------------------------------------
    // 2.2.3.1 Packet header
    // --------------------------------------------------------------------------------

    constexpr std::uint32_t k_packet_header_size = 8;
    constexpr std::uint32_t k_min_packet_size    = 512;   // 2.2.3.1.3
    constexpr std::uint32_t k_max_packet_size    = 32767; // 2.2.3.1.3
    constexpr std::uint32_t k_default_packet_size = 4096; // 2.2.3.1.3

    // 2.2.3.1.1 Type
    constexpr std::uint8_t k_pkt_sql_batch      = 1;
    constexpr std::uint8_t k_pkt_pre_tds7_login = 2;
    constexpr std::uint8_t k_pkt_rpc            = 3;
    constexpr std::uint8_t k_pkt_tabular_result = 4;
    constexpr std::uint8_t k_pkt_attention      = 6;
    constexpr std::uint8_t k_pkt_bulk_load      = 7;
    constexpr std::uint8_t k_pkt_fedauth_token  = 8; // 7.4
    constexpr std::uint8_t k_pkt_transaction_mgr = 14;
    constexpr std::uint8_t k_pkt_login7         = 16;
    constexpr std::uint8_t k_pkt_sspi           = 17;
    constexpr std::uint8_t k_pkt_prelogin       = 18;

    /**
     * Message types a TDS 7.1 client may send (2.2.3.1.1 second table,
     * minus the 7.4 federated authentication token)
     */
    inline bool is_client_packet_type(std::uint8_t t) {
        switch (t) {
            case k_pkt_sql_batch:
            case k_pkt_rpc:
            case k_pkt_attention:
            case k_pkt_bulk_load:
            case k_pkt_transaction_mgr:
            case k_pkt_login7:
            case k_pkt_sspi:
            case k_pkt_prelogin:
                return true;
            default:
                return false;
        }
    }

    // 2.2.3.1.2 Status. (The extracted table is shifted by one row; the
    // values follow the order of the descriptions and 2.2.1.7.)
    constexpr std::uint8_t k_status_normal          = 0x00;
    constexpr std::uint8_t k_status_eom             = 0x01;
    constexpr std::uint8_t k_status_ignore          = 0x02;
    constexpr std::uint8_t k_status_resetconnection = 0x08; // introduced in 7.1
    constexpr std::uint8_t k_status_resetconn_skiptran = 0x10; // 7.3: not 7.1
    // Bits a 7.1 client may set
    constexpr std::uint8_t k_status_defined_mask_71 =
        k_status_eom | k_status_ignore | k_status_resetconnection;

    // --------------------------------------------------------------------------------
    // 2.2.5.8 / 2.2.7 Tokens
    // --------------------------------------------------------------------------------

    constexpr std::uint8_t k_tok_offset       = 0x78; // 7.1 only (removed in 7.2)
    constexpr std::uint8_t k_tok_returnstatus = 0x79;
    constexpr std::uint8_t k_tok_colmetadata  = 0x81;
    constexpr std::uint8_t k_tok_altmetadata  = 0x88;
    constexpr std::uint8_t k_tok_dataclassification = 0xA3; // 7.4
    constexpr std::uint8_t k_tok_tabname      = 0xA4;
    constexpr std::uint8_t k_tok_colinfo      = 0xA5;
    constexpr std::uint8_t k_tok_order        = 0xA9;
    constexpr std::uint8_t k_tok_error        = 0xAA;
    constexpr std::uint8_t k_tok_info         = 0xAB;
    constexpr std::uint8_t k_tok_returnvalue  = 0xAC;
    constexpr std::uint8_t k_tok_loginack     = 0xAD;
    constexpr std::uint8_t k_tok_featureextack = 0xAE; // 7.4
    constexpr std::uint8_t k_tok_row          = 0xD1;
    constexpr std::uint8_t k_tok_nbcrow       = 0xD2; // 7.3
    constexpr std::uint8_t k_tok_altrow       = 0xD3;
    constexpr std::uint8_t k_tok_envchange    = 0xE3;
    constexpr std::uint8_t k_tok_sessionstate = 0xE4; // 7.4
    constexpr std::uint8_t k_tok_sspi         = 0xED;
    constexpr std::uint8_t k_tok_fedauthinfo  = 0xEE; // 7.4
    constexpr std::uint8_t k_tok_done         = 0xFD;
    constexpr std::uint8_t k_tok_doneproc     = 0xFE;
    constexpr std::uint8_t k_tok_doneinproc   = 0xFF;

    // 2.2.7.6 DONE status bits
    constexpr std::uint16_t k_done_final    = 0x0000;
    constexpr std::uint16_t k_done_more     = 0x0001;
    constexpr std::uint16_t k_done_error    = 0x0002;
    constexpr std::uint16_t k_done_inxact   = 0x0004;
    constexpr std::uint16_t k_done_count    = 0x0010;
    constexpr std::uint16_t k_done_attn     = 0x0020;
    constexpr std::uint16_t k_done_srverror = 0x0100;

    // DONE/DONEPROC/DONEINPROC body size in TDS 7.1: Status(2) CurCmd(2)
    // DoneRowCount(LONG, 4). (8 bytes in 7.2+, note <44>.)
    constexpr std::uint32_t k_done_body_size_71 = 8;

    // 2.2.7.9 ENVCHANGE types valid in TDS 7.1
    constexpr std::uint8_t k_env_database        = 1;
    constexpr std::uint8_t k_env_language        = 2;
    constexpr std::uint8_t k_env_charset         = 3;
    constexpr std::uint8_t k_env_packet_size     = 4;
    constexpr std::uint8_t k_env_unicode_lcid    = 5;
    constexpr std::uint8_t k_env_unicode_cmpflags = 6;
    constexpr std::uint8_t k_env_sql_collation   = 7;
    // 8..20 are TDS 7.2+ (transactions, mirroring, routing, ...)

    // --------------------------------------------------------------------------------
    // 2.2.5.4 Data types
    // --------------------------------------------------------------------------------

    constexpr std::uint8_t k_NULLTYPE      = 0x1F; // 2.2.5.4.1

    // 2.2.5.4.2 fixed-length
    constexpr std::uint8_t k_INT1TYPE      = 0x30;
    constexpr std::uint8_t k_BITTYPE       = 0x32;
    constexpr std::uint8_t k_INT2TYPE      = 0x34;
    constexpr std::uint8_t k_INT4TYPE      = 0x38;
    constexpr std::uint8_t k_DATETIM4TYPE  = 0x3A;
    constexpr std::uint8_t k_FLT4TYPE      = 0x3B;
    constexpr std::uint8_t k_MONEYTYPE     = 0x3C;
    constexpr std::uint8_t k_DATETIMETYPE  = 0x3D;
    constexpr std::uint8_t k_FLT8TYPE      = 0x3E;
    constexpr std::uint8_t k_MONEY4TYPE    = 0x7A;
    constexpr std::uint8_t k_INT8TYPE      = 0x7F;

    // 2.2.5.4.3 variable-length, BYTELEN
    constexpr std::uint8_t k_GUIDTYPE      = 0x24;
    constexpr std::uint8_t k_INTNTYPE      = 0x26;
    constexpr std::uint8_t k_DECIMALTYPE   = 0x37; // legacy
    constexpr std::uint8_t k_NUMERICTYPE   = 0x3F; // legacy
    constexpr std::uint8_t k_BITNTYPE      = 0x68;
    constexpr std::uint8_t k_DECIMALNTYPE  = 0x6A;
    constexpr std::uint8_t k_NUMERICNTYPE  = 0x6C;
    constexpr std::uint8_t k_FLTNTYPE      = 0x6D;
    constexpr std::uint8_t k_MONEYNTYPE    = 0x6E;
    constexpr std::uint8_t k_DATETIMNTYPE  = 0x6F;
    constexpr std::uint8_t k_CHARTYPE      = 0x2F; // legacy
    constexpr std::uint8_t k_VARCHARTYPE   = 0x27; // legacy
    constexpr std::uint8_t k_BINARYTYPE    = 0x2D; // legacy
    constexpr std::uint8_t k_VARBINARYTYPE = 0x25; // legacy

    // USHORTLEN
    constexpr std::uint8_t k_BIGVARBINTYPE = 0xA5;
    constexpr std::uint8_t k_BIGVARCHRTYPE = 0xA7;
    constexpr std::uint8_t k_BIGBINARYTYPE = 0xAD;
    constexpr std::uint8_t k_BIGCHARTYPE   = 0xAF;
    constexpr std::uint8_t k_NVARCHARTYPE  = 0xE7;
    constexpr std::uint8_t k_NCHARTYPE     = 0xEF;

    // LONGLEN
    constexpr std::uint8_t k_TEXTTYPE      = 0x23;
    constexpr std::uint8_t k_IMAGETYPE     = 0x22;
    constexpr std::uint8_t k_NTEXTTYPE     = 0x63;
    constexpr std::uint8_t k_SSVARIANTTYPE = 0x62;

    // Not TDS 7.1: dates (7.3), XML/UDT (7.2), TVP (7.3)
    constexpr std::uint8_t k_DATENTYPE     = 0x28;
    constexpr std::uint8_t k_XMLTYPE       = 0xF1;
    constexpr std::uint8_t k_UDTTYPE       = 0xF0;

    // Largest (N)VARCHAR/(VAR)BINARY/(N)CHAR value in 7.1, in bytes
    constexpr std::uint16_t k_max_short_len = 8000;

    // A 5-byte collation (2.2.5.1.2): SQL_Latin1_General_CP1_CI_AS
    constexpr std::uint8_t k_collation_latin1_ci_as [5] = {0x09, 0x04, 0xD0, 0x00, 0x34};

    // --------------------------------------------------------------------------------
    // 2.2.6.6 RPC
    // --------------------------------------------------------------------------------

    // ProcID values (NameLenProcID == 0xFFFF)
    constexpr std::uint16_t k_proc_cursor          = 1;
    constexpr std::uint16_t k_proc_cursoropen      = 2;
    constexpr std::uint16_t k_proc_cursorprepare   = 3;
    constexpr std::uint16_t k_proc_cursorexecute   = 4;
    constexpr std::uint16_t k_proc_cursorprepexec  = 5;
    constexpr std::uint16_t k_proc_cursorunprepare = 6;
    constexpr std::uint16_t k_proc_cursorfetch     = 7;
    constexpr std::uint16_t k_proc_cursoroption    = 8;
    constexpr std::uint16_t k_proc_cursorclose     = 9;
    constexpr std::uint16_t k_proc_executesql      = 10;
    constexpr std::uint16_t k_proc_prepare         = 11;
    constexpr std::uint16_t k_proc_execute         = 12;
    constexpr std::uint16_t k_proc_prepexec        = 13;
    constexpr std::uint16_t k_proc_prepexecrpc     = 14;
    constexpr std::uint16_t k_proc_unprepare       = 15;

    // OptionFlags
    constexpr std::uint16_t k_rpc_opt_with_recomp   = 0x0001;
    constexpr std::uint16_t k_rpc_opt_no_metadata   = 0x0002;
    constexpr std::uint16_t k_rpc_opt_reuse_metadata = 0x0004;

    // Parameter StatusFlags
    constexpr std::uint8_t k_param_by_ref_value  = 0x01;
    constexpr std::uint8_t k_param_default_value = 0x02;

} // namespace tds71

#endif
