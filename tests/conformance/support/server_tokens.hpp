/**
 * _________________________________________________
 * TDS 7.1 conformance harness: server token builders
 *
 * Builds tabular-result token streams in the TDS 7.1
 * layout (MS-TDS 2.2.7), and splits them into packets
 * (2.2.3). Field order and widths are taken from the
 * spec; every builder cites its section.
 *
 * @file   server_tokens.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_SERVER_TOKENS_HPP
#define TDSL_CONFORMANCE_SERVER_TOKENS_HPP

#include "wire.hpp"
#include "tds71_spec.hpp"

#include <string>
#include <vector>

namespace tds71 {

    // --------------------------------------------------------------------------------
    // 2.2.3 Packets
    // --------------------------------------------------------------------------------

    /**
     * Split @p payload into packets of at most @p packet_size bytes
     * (header included). EOM is set on the last packet only; PacketID
     * starts at 1 and increments (2.2.3.1.5). An empty payload makes one
     * header-only packet.
     */
    inline bytes packetize(std::uint8_t type, const bytes & payload,
                           std::uint32_t packet_size = k_default_packet_size,
                           std::uint16_t spid = 0x0034) {
        bytes out;
        const std::size_t max_data = packet_size - k_packet_header_size;
        std::size_t pos            = 0;
        std::uint8_t packet_id     = 1;
        do {
            const std::size_t n = (payload.size() - pos) > max_data ? max_data : (payload.size() - pos);
            const bool last     = (pos + n == payload.size());
            writer w;
            w.u8(type)
                .u8(last ? k_status_eom : k_status_normal)
                .u16be(static_cast<std::uint16_t>(n + k_packet_header_size))
                .u16be(spid)
                .u8(packet_id++)
                .u8(0);
            out.insert(out.end(), w.buf.begin(), w.buf.end());
            out.insert(out.end(), payload.begin() + static_cast<std::ptrdiff_t>(pos),
                       payload.begin() + static_cast<std::ptrdiff_t>(pos + n));
            pos += n;
        } while (pos < payload.size());
        return out;
    }

    /**
     * One packet with explicit header fields, for malformed-header tests
     */
    inline bytes raw_packet(std::uint8_t type, std::uint8_t status, const bytes & data,
                            std::uint16_t length_override = 0) {
        writer w;
        w.u8(type)
            .u8(status)
            .u16be(length_override ? length_override
                                   : static_cast<std::uint16_t>(data.size() + k_packet_header_size))
            .u16be(0)
            .u8(1)
            .u8(0)
            .raw(data);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // Completion tokens: 2.2.7.6 DONE, 2.2.7.7 DONEINPROC, 2.2.7.8 DONEPROC
    // TDS 7.1: Status USHORT, CurCmd USHORT, DoneRowCount LONG (note <44>)
    // --------------------------------------------------------------------------------

    inline bytes done_generic(std::uint8_t token, std::uint16_t status, std::uint32_t rowcount = 0,
                              std::uint16_t curcmd = 0xC1 /* SELECT */) {
        writer w;
        w.u8(token).u16le(status).u16le(curcmd).u32le(rowcount);
        return w.buf;
    }

    inline bytes done(std::uint16_t status, std::uint32_t rowcount = 0,
                      std::uint16_t curcmd = 0xC1) {
        return done_generic(k_tok_done, status, rowcount, curcmd);
    }

    inline bytes doneproc(std::uint16_t status, std::uint32_t rowcount = 0,
                          std::uint16_t curcmd = 0xE0 /* EXECUTE */) {
        return done_generic(k_tok_doneproc, status, rowcount, curcmd);
    }

    inline bytes doneinproc(std::uint16_t status, std::uint32_t rowcount = 0,
                            std::uint16_t curcmd = 0xC1) {
        return done_generic(k_tok_doneinproc, status, rowcount, curcmd);
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.9 ENVCHANGE: Length USHORT, Type BYTE, NewValue, OldValue
    // --------------------------------------------------------------------------------

    /**
     * B_VARCHAR-valued ENVCHANGE (types 1, 2, 3, 4, 5, 6)
     */
    inline bytes envchange(std::uint8_t type, const std::u16string & new_value,
                           const std::u16string & old_value) {
        writer body;
        body.u8(type).b_varchar(new_value).b_varchar(old_value);
        writer w;
        w.u8(k_tok_envchange).u16le(static_cast<std::uint16_t>(body.size())).raw(body.buf);
        return w.buf;
    }

    /**
     * B_VARBYTE-valued ENVCHANGE (type 7, SQL collation)
     */
    inline bytes envchange_bytes(std::uint8_t type, const bytes & new_value,
                                 const bytes & old_value) {
        writer body;
        body.u8(type).b_varbyte(new_value).b_varbyte(old_value);
        writer w;
        w.u8(k_tok_envchange).u16le(static_cast<std::uint16_t>(body.size())).raw(body.buf);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.10 ERROR / 2.2.7.13 INFO
    // Length USHORT, Number LONG, State BYTE, Class BYTE, MsgText US_VARCHAR,
    // ServerName B_VARCHAR, ProcName B_VARCHAR, LineNumber USHORT (TDS 7.1;
    // LONG from 7.2)
    // --------------------------------------------------------------------------------

    inline bytes message_token(std::uint8_t token, std::uint32_t number, std::uint8_t state,
                               std::uint8_t class_, const std::u16string & text,
                               const std::u16string & server = u"SQL2000",
                               const std::u16string & proc = u"", std::uint16_t line = 1) {
        writer body;
        body.u32le(number).u8(state).u8(class_).us_varchar(text).b_varchar(server).b_varchar(proc);
        body.u16le(line);
        writer w;
        w.u8(token).u16le(static_cast<std::uint16_t>(body.size())).raw(body.buf);
        return w.buf;
    }

    inline bytes info(std::uint32_t number, const std::u16string & text, std::uint8_t class_ = 0,
                      std::uint8_t state = 1) {
        return message_token(k_tok_info, number, state, class_, text);
    }

    inline bytes error(std::uint32_t number, const std::u16string & text,
                       std::uint8_t class_ = 16, std::uint8_t state = 1) {
        return message_token(k_tok_error, number, state, class_, text);
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.14 LOGINACK
    // Length USHORT, Interface BYTE, TDSVersion DWORD, ProgName B_VARCHAR,
    // ProgVersion (MajorVer, MinorVer, BuildNumHi, BuildNumLow)
    // --------------------------------------------------------------------------------

    inline bytes loginack(const std::uint8_t (&version) [4] = k_loginack_version_71_rev1,
                          std::uint8_t interface_ = 1 /* SQL_TSQL */,
                          const std::u16string & prog = u"Microsoft SQL Server",
                          std::uint8_t major = 8, std::uint8_t minor = 0,
                          std::uint16_t build = 2039) {
        writer body;
        body.u8(interface_).raw({version [0], version [1], version [2], version [3]});
        body.b_varchar(prog).u8(major).u8(minor).u8(static_cast<std::uint8_t>(build >> 8));
        body.u8(static_cast<std::uint8_t>(build & 0xFF));
        writer w;
        w.u8(k_tok_loginack).u16le(static_cast<std::uint16_t>(body.size())).raw(body.buf);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.18 RETURNSTATUS: Value LONG
    // --------------------------------------------------------------------------------

    inline bytes returnstatus(std::int32_t value) {
        writer w;
        w.u8(k_tok_returnstatus).u32le(static_cast<std::uint32_t>(value));
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.16 OFFSET (7.1 only): Identifier USHORT, OffSetLen USHORT
    // --------------------------------------------------------------------------------

    inline bytes offset(std::uint16_t identifier, std::uint16_t offset_len) {
        writer w;
        w.u8(k_tok_offset).u16le(identifier).u16le(offset_len);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.17 ORDER: Length USHORT, ColNum USHORT * n
    // --------------------------------------------------------------------------------

    inline bytes order(const std::vector<std::uint16_t> & cols) {
        writer w;
        w.u8(k_tok_order).u16le(static_cast<std::uint16_t>(cols.size() * 2));
        for (auto c : cols) {
            w.u16le(c);
        }
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.3 COLINFO: Length USHORT, then per column ColNum BYTE,
    // TableNum BYTE, Status BYTE, [ColName B_VARCHAR if Status & 0x20]
    // --------------------------------------------------------------------------------

    struct colinfo_entry {
        std::uint8_t colnum;
        std::uint8_t tablenum;
        std::uint8_t status;
        std::u16string name; // sent when status & 0x20 (DIFFERENT_NAME)
    };

    inline bytes colinfo(const std::vector<colinfo_entry> & entries) {
        writer body;
        for (const auto & e : entries) {
            body.u8(e.colnum).u8(e.tablenum).u8(e.status);
            if (e.status & 0x20) {
                body.b_varchar(e.name);
            }
        }
        writer w;
        w.u8(k_tok_colinfo).u16le(static_cast<std::uint16_t>(body.size())).raw(body.buf);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.23 TABNAME: Length USHORT, then TableName (7.1 Rev 1: one or
    // more US_VARCHAR parts per table; see REQUIREMENTS.md). Built as one
    // US_VARCHAR per table name, which is what the token's length covers.
    // --------------------------------------------------------------------------------

    inline bytes tabname(const std::vector<std::u16string> & names) {
        writer body;
        for (const auto & n : names) {
            body.us_varchar(n);
        }
        writer w;
        w.u8(k_tok_tabname).u16le(static_cast<std::uint16_t>(body.size())).raw(body.buf);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // Generic token with a USHORT length (2.2.4.2.1.3), e.g. SSPI or a
    // token value the client does not know
    // --------------------------------------------------------------------------------

    inline bytes varlen_token(std::uint8_t token, const bytes & body) {
        writer w;
        w.u8(token).u16le(static_cast<std::uint16_t>(body.size())).raw(body);
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // 2.2.7.4 COLMETADATA and 2.2.7.20 ROW (TDS 7.1 layout)
    //
    // COLMETADATA = TokenType Count:USHORT *ColumnData
    // ColumnData  = UserType:USHORT (7.1) Flags:USHORT TYPE_INFO
    //               [TableName (text/ntext/image)] ColName:B_VARCHAR
    // --------------------------------------------------------------------------------

    enum class len_class
    {
        fixed,     // no TYPE_VARLEN
        bytelen,   // 1-byte length
        bytelen_ps,// 1-byte length + precision + scale (decimal/numeric)
        ushortlen, // 2-byte length
        longlen,   // 4-byte length (text/ntext/image/sql_variant)
    };

    struct column {
        std::uint8_t type        = 0;
        len_class cls            = len_class::fixed;
        std::uint32_t maxlen     = 0;  // for variable-length types
        std::uint8_t precision   = 0;
        std::uint8_t scale       = 0;
        bool collation           = false;
        bool textptr             = false; // text/ntext/image: TableName + textptr in rows
        std::u16string table     = u"dbo.t";
        std::u16string name      = u"c";
        std::uint16_t user_type  = 0;
        std::uint16_t flags      = 0x0001; // fNullable (2.2.7.4)

        column & named(const std::u16string & n) {
            name = n;
            return *this;
        }
    };

    // Column factories, by spec type
    inline column fixed_col(std::uint8_t type) {
        column c;
        c.type  = type;
        c.cls   = len_class::fixed;
        c.flags = 0x0000; // a non-nullable column (fixed types are never nullable)
        return c;
    }

    inline column bytelen_col(std::uint8_t type, std::uint8_t maxlen) {
        column c;
        c.type   = type;
        c.cls    = len_class::bytelen;
        c.maxlen = maxlen;
        return c;
    }

    inline column decimal_col(std::uint8_t type, std::uint8_t precision, std::uint8_t scale) {
        column c;
        c.type      = type;
        c.cls       = len_class::bytelen_ps;
        c.precision = precision;
        c.scale     = scale;
        c.maxlen    = precision <= 9 ? 5 : precision <= 19 ? 9 : precision <= 28 ? 13 : 17;
        return c;
    }

    inline column ushort_col(std::uint8_t type, std::uint16_t maxlen) {
        column c;
        c.type      = type;
        c.cls       = len_class::ushortlen;
        c.maxlen    = maxlen;
        c.collation = (type == k_BIGVARCHRTYPE || type == k_BIGCHARTYPE ||
                       type == k_NVARCHARTYPE || type == k_NCHARTYPE);
        return c;
    }

    inline column text_col(std::uint8_t type, std::uint32_t maxlen = 0x7FFFFFFF) {
        column c;
        c.type      = type;
        c.cls       = len_class::longlen;
        c.maxlen    = maxlen;
        c.collation = (type == k_TEXTTYPE || type == k_NTEXTTYPE);
        c.textptr   = true;
        return c;
    }

    inline void write_type_info(writer & w, const column & c) {
        w.u8(c.type);
        switch (c.cls) {
            case len_class::fixed:
                break;
            case len_class::bytelen:
                w.u8(static_cast<std::uint8_t>(c.maxlen));
                break;
            case len_class::bytelen_ps:
                w.u8(static_cast<std::uint8_t>(c.maxlen)).u8(c.precision).u8(c.scale);
                break;
            case len_class::ushortlen:
                w.u16le(static_cast<std::uint16_t>(c.maxlen));
                break;
            case len_class::longlen:
                w.u32le(c.maxlen);
                break;
        }
        if (c.collation) {
            const auto & k = k_collation_latin1_ci_as;
            w.raw({k [0], k [1], k [2], k [3], k [4]});
        }
    }

    inline bytes colmetadata(const std::vector<column> & cols) {
        writer w;
        w.u8(k_tok_colmetadata).u16le(static_cast<std::uint16_t>(cols.size()));
        for (const auto & c : cols) {
            w.u16le(c.user_type).u16le(c.flags);
            write_type_info(w, c);
            if (c.textptr) {
                // TableName: US_VARCHAR in TDS 7.1 (multi-part from 7.2)
                w.us_varchar(c.table);
            }
            w.b_varchar(c.name);
        }
        return w.buf;
    }

    /**
     * One ROW value, encoded by its column's length class (TYPE_VARBYTE)
     */
    struct value {
        bool is_null = false;
        bytes data;

        static value null() {
            value v;
            v.is_null = true;
            return v;
        }

        static value of(bytes b) {
            value v;
            v.data = std::move(b);
            return v;
        }
    };

    inline void write_value(writer & w, const column & c, const value & v) {
        switch (c.cls) {
            case len_class::fixed:
                // Fixed-length values have no length prefix and can't be NULL
                w.raw(v.data);
                break;
            case len_class::bytelen:
            case len_class::bytelen_ps:
                if (v.is_null) {
                    w.u8(0x00);
                }
                else {
                    w.u8(static_cast<std::uint8_t>(v.data.size())).raw(v.data);
                }
                break;
            case len_class::ushortlen:
                if (v.is_null) {
                    w.u16le(0xFFFF); // CHARBIN_NULL
                }
                else {
                    w.u16le(static_cast<std::uint16_t>(v.data.size())).raw(v.data);
                }
                break;
            case len_class::longlen:
                if (c.textptr) {
                    if (v.is_null) {
                        w.u8(0x00); // TextPointer length 0: NULL, nothing follows
                    }
                    else {
                        const bytes textptr(16, 0xAB);
                        const bytes timestamp(8, 0xCD);
                        w.b_varbyte(textptr).raw(timestamp);
                        w.u32le(static_cast<std::uint32_t>(v.data.size())).raw(v.data);
                    }
                }
                else {
                    if (v.is_null) {
                        w.u32le(0);
                    }
                    else {
                        w.u32le(static_cast<std::uint32_t>(v.data.size())).raw(v.data);
                    }
                }
                break;
        }
    }

    inline bytes row(const std::vector<column> & cols, const std::vector<value> & values) {
        writer w;
        w.u8(k_tok_row);
        for (std::size_t i = 0; i < cols.size(); i++) {
            write_value(w, cols [i], values [i]);
        }
        return w.buf;
    }

    // --------------------------------------------------------------------------------
    // Canned responses
    // --------------------------------------------------------------------------------

    /**
     * A login response shaped like SQL Server 2000's (4.4): database and
     * language changes with their INFO messages, the packet size, the
     * LOGINACK, and a final DONE.
     */
    inline bytes standard_login_response(const std::u16string & packet_size = u"4096") {
        return concat({envchange(k_env_database, u"master", u"master"),
                       info(5701, u"Changed database context to 'master'."),
                       envchange(k_env_language, u"us_english", u""),
                       info(5703, u"Changed language setting to us_english."),
                       envchange(k_env_packet_size, packet_size, packet_size), loginack(),
                       done(k_done_final, 0, 0)});
    }

    /**
     * A failed login (3.3.5.5): ERROR 18456 and a DONE with DONE_ERROR,
     * no LOGINACK
     */
    inline bytes failed_login_response() {
        return concat({error(18456, u"Login failed for user 'sa'.", 14),
                       done(k_done_error, 0, 0)});
    }

    // Little-endian encodings of values, for ROW data
    inline bytes le16(std::uint16_t v) {
        writer w;
        w.u16le(v);
        return w.buf;
    }
    inline bytes le32(std::uint32_t v) {
        writer w;
        w.u32le(v);
        return w.buf;
    }
    inline bytes le64(std::uint64_t v) {
        writer w;
        w.u64le(v);
        return w.buf;
    }
    inline bytes utf16(const std::u16string & s) {
        writer w;
        w.ucs2(s);
        return w.buf;
    }

} // namespace tds71

#endif
