/**
 * _________________________________________________
 * TDS 7.1 conformance harness: client message decoders
 *
 * Strict decoders for the messages a TDS 7.1 client
 * sends: LOGIN7 (2.2.6.4), SQLBatch (2.2.6.7) and RPC
 * (2.2.6.6). They decode the 7.1 layout (no ALL_HEADERS,
 * 86-byte LOGIN7 fixed part) and throw tds71::truncated
 * when a length or offset field points outside the
 * message.
 *
 * @file   client_messages.hpp
 *
 * SPDX-License-Identifier:    MIT
 * _________________________________________________
 */

#ifndef TDSL_CONFORMANCE_CLIENT_MESSAGES_HPP
#define TDSL_CONFORMANCE_CLIENT_MESSAGES_HPP

#include "wire.hpp"
#include "tds71_spec.hpp"

#include <string>
#include <vector>

namespace tds71 {

    // --------------------------------------------------------------------------------
    // 2.2.6.4 LOGIN7
    // --------------------------------------------------------------------------------

    /**
     * An (ib, cch) pair of the offset/length table, and the string it
     * points to
     */
    struct login7_ref {
        std::uint16_t ib  = 0;
        std::uint16_t cch = 0; // characters (bytes for cbSSPI / cbUnused)
        bytes raw;             // the referenced bytes
    };

    struct login7 {
        // Fixed header (offsets 0..35)
        std::uint32_t length         = 0;
        std::uint8_t tds_version [4] = {};
        std::uint32_t packet_size    = 0;
        std::uint32_t client_prog_ver = 0;
        std::uint32_t client_pid     = 0;
        std::uint32_t connection_id  = 0;
        std::uint8_t option_flags1   = 0;
        std::uint8_t option_flags2   = 0;
        std::uint8_t type_flags      = 0;
        std::uint8_t reserved_or_of3 = 0; // offset 27: reserved in 7.1
        std::uint32_t client_timezone = 0;
        std::uint8_t client_lcid [4] = {};

        // Offset/length table (offsets 36..85)
        login7_ref host_name, user_name, password, app_name, server_name, unused, clt_int_name,
            language, database, sspi, atch_db_file;
        std::uint8_t client_id [6] = {};

        // Decoded strings (UCS-2); the password is de-obfuscated
        std::u16string host, user, pass, app, server, library, lang, db, atchdb;

        // The lowest ib among non-empty and empty variable fields: where
        // the data section starts (86 for a strict 7.1 login)
        std::size_t data_start = 0;
    };

    /**
     * Reverse the password obfuscation of 2.2.6.4: the client swaps
     * the nibbles, then XORs with 0xA5; the server XORs, then swaps.
     */
    inline std::uint8_t deobfuscate(std::uint8_t b) {
        const std::uint8_t x = static_cast<std::uint8_t>(b ^ 0xA5);
        return static_cast<std::uint8_t>(((x & 0x0F) << 4) | ((x & 0xF0) >> 4));
    }

    inline std::uint8_t obfuscate(std::uint8_t b) {
        const std::uint8_t s = static_cast<std::uint8_t>(((b & 0x0F) << 4) | ((b & 0xF0) >> 4));
        return static_cast<std::uint8_t>(s ^ 0xA5);
    }

    /**
     * Decode a LOGIN7 payload in the TDS 7.1 layout. (cbSSPI and cbUnused
     * count bytes; every other length counts UCS-2 characters.)
     */
    inline login7 decode_login7(const bytes & p) {
        login7 l;
        reader r(p);
        l.length = r.u32le("Length");
        for (auto & b : l.tds_version) {
            b = r.u8("TDSVersion");
        }
        l.packet_size     = r.u32le("PacketSize");
        l.client_prog_ver = r.u32le("ClientProgVer");
        l.client_pid      = r.u32le("ClientPID");
        l.connection_id   = r.u32le("ConnectionID");
        l.option_flags1   = r.u8("OptionFlags1");
        l.option_flags2   = r.u8("OptionFlags2");
        l.type_flags      = r.u8("TypeFlags");
        l.reserved_or_of3 = r.u8("OptionFlags3/reserved");
        l.client_timezone = r.u32le("ClientTimeZone");
        for (auto & b : l.client_lcid) {
            b = r.u8("ClientLCID");
        }

        auto ref = [&](login7_ref & f, const char * name) {
            f.ib  = r.u16le(name);
            f.cch = r.u16le(name);
        };
        ref(l.host_name, "ibHostName");
        ref(l.user_name, "ibUserName");
        ref(l.password, "ibPassword");
        ref(l.app_name, "ibAppName");
        ref(l.server_name, "ibServerName");
        ref(l.unused, "ibUnused");
        ref(l.clt_int_name, "ibCltIntName");
        ref(l.language, "ibLanguage");
        ref(l.database, "ibDatabase");
        for (auto & b : l.client_id) {
            b = r.u8("ClientID");
        }
        ref(l.sspi, "ibSSPI");
        ref(l.atch_db_file, "ibAtchDBFile");

        // Resolve the references. cch counts characters (2 bytes each),
        // except cbSSPI and cbUnused, which count bytes.
        auto resolve = [&](login7_ref & f, bool counts_bytes, const char * name) {
            const std::size_t nbytes = counts_bytes ? f.cch : static_cast<std::size_t>(f.cch) * 2;
            reader sub(p, f.ib);
            f.raw = sub.take(nbytes, name);
        };
        resolve(l.host_name, false, "HostName data");
        resolve(l.user_name, false, "UserName data");
        resolve(l.password, false, "Password data");
        resolve(l.app_name, false, "AppName data");
        resolve(l.server_name, false, "ServerName data");
        resolve(l.unused, true, "Unused data");
        resolve(l.clt_int_name, false, "CltIntName data");
        resolve(l.language, false, "Language data");
        resolve(l.database, false, "Database data");
        resolve(l.sspi, true, "SSPI data");
        resolve(l.atch_db_file, false, "AtchDBFile data");

        auto to_u16 = [](const bytes & b) {
            std::u16string s;
            for (std::size_t i = 0; i + 1 < b.size(); i += 2) {
                s.push_back(static_cast<char16_t>(b [i] | (b [i + 1] << 8)));
            }
            return s;
        };
        l.host    = to_u16(l.host_name.raw);
        l.user    = to_u16(l.user_name.raw);
        bytes clear;
        for (auto b : l.password.raw) {
            clear.push_back(deobfuscate(b));
        }
        l.pass    = to_u16(clear);
        l.app     = to_u16(l.app_name.raw);
        l.server  = to_u16(l.server_name.raw);
        l.library = to_u16(l.clt_int_name.raw);
        l.lang    = to_u16(l.language.raw);
        l.db      = to_u16(l.database.raw);
        l.atchdb  = to_u16(l.atch_db_file.raw);

        l.data_start = p.size();
        for (const login7_ref * f : {&l.host_name, &l.user_name, &l.password, &l.app_name,
                                     &l.server_name, &l.clt_int_name, &l.language, &l.database,
                                     &l.atch_db_file}) {
            if (f->ib < l.data_start) {
                l.data_start = f->ib;
            }
        }
        return l;
    }

    // --------------------------------------------------------------------------------
    // 2.2.6.7 SQLBatch (7.1): the UCS-2 text, nothing else
    // --------------------------------------------------------------------------------

    inline std::u16string decode_sqlbatch_71(const bytes & p) {
        if (p.size() % 2) {
            throw truncated("SQLBatch payload has an odd number of bytes (not UCS-2)");
        }
        reader r(p);
        return r.ucs2(p.size() / 2, "SQLText");
    }

    // --------------------------------------------------------------------------------
    // 2.2.6.6 RPC Request (7.1)
    // --------------------------------------------------------------------------------

    struct rpc_param {
        std::u16string name;
        std::uint8_t status = 0;
        std::uint8_t type   = 0;
        // TYPE_INFO
        std::uint32_t maxlen  = 0;
        std::uint8_t precision = 0;
        std::uint8_t scale     = 0;
        bool has_collation     = false;
        std::uint8_t collation [5] = {};
        // TYPE_VARBYTE
        bool is_null = false;
        bytes value;
    };

    struct rpc_batch {
        bool by_id            = false;
        std::uint16_t proc_id = 0;
        std::u16string proc_name;
        std::uint16_t option_flags = 0;
        std::vector<rpc_param> params;
    };

    struct rpc_request {
        std::vector<rpc_batch> batches;
        std::vector<std::uint8_t> separators; // the byte between batches
    };

    /**
     * Read one TYPE_INFO + TYPE_VARBYTE pair (2.2.5.6, 2.2.5.2.3), as a
     * 7.1 client sends it in an RPC parameter
     */
    inline void read_param_type_and_value(reader & r, rpc_param & prm) {
        prm.type = r.u8("TYPE_INFO type");
        switch (prm.type) {
            // fixed-length: no TYPE_VARLEN, value of the type's size
            case k_INT1TYPE:
            case k_BITTYPE:
                prm.value = r.take(1, "fixed value");
                return;
            case k_INT2TYPE:
                prm.value = r.take(2, "fixed value");
                return;
            case k_INT4TYPE:
            case k_DATETIM4TYPE:
            case k_FLT4TYPE:
            case k_MONEY4TYPE:
                prm.value = r.take(4, "fixed value");
                return;
            case k_MONEYTYPE:
            case k_DATETIMETYPE:
            case k_FLT8TYPE:
            case k_INT8TYPE:
                prm.value = r.take(8, "fixed value");
                return;
            case k_NULLTYPE:
                prm.is_null = true;
                return;

            // BYTELEN
            case k_GUIDTYPE:
            case k_INTNTYPE:
            case k_BITNTYPE:
            case k_FLTNTYPE:
            case k_MONEYNTYPE:
            case k_DATETIMNTYPE:
            case k_CHARTYPE:
            case k_VARCHARTYPE:
            case k_BINARYTYPE:
            case k_VARBINARYTYPE: {
                prm.maxlen     = r.u8("TYPE_VARLEN (BYTELEN)");
                const auto len = r.u8("value length (BYTELEN)");
                prm.is_null    = (len == 0) && prm.type != k_CHARTYPE &&
                              prm.type != k_VARCHARTYPE && prm.type != k_BINARYTYPE &&
                              prm.type != k_VARBINARYTYPE;
                prm.value      = r.take(len, "value");
                return;
            }
            case k_DECIMALNTYPE:
            case k_NUMERICNTYPE:
            case k_DECIMALTYPE:
            case k_NUMERICTYPE: {
                prm.maxlen     = r.u8("TYPE_VARLEN (decimal)");
                prm.precision  = r.u8("PRECISION");
                prm.scale      = r.u8("SCALE");
                const auto len = r.u8("value length (decimal)");
                prm.is_null    = (len == 0);
                prm.value      = r.take(len, "value");
                return;
            }

            // USHORTLEN
            case k_BIGVARBINTYPE:
            case k_BIGBINARYTYPE:
            case k_BIGVARCHRTYPE:
            case k_BIGCHARTYPE:
            case k_NVARCHARTYPE:
            case k_NCHARTYPE: {
                prm.maxlen = r.u16le("TYPE_VARLEN (USHORTLEN)");
                if (prm.type == k_BIGVARCHRTYPE || prm.type == k_BIGCHARTYPE ||
                    prm.type == k_NVARCHARTYPE || prm.type == k_NCHARTYPE) {
                    prm.has_collation = true;
                    for (auto & b : prm.collation) {
                        b = r.u8("COLLATION");
                    }
                }
                const auto len = r.u16le("value length (USHORTLEN)");
                if (len == 0xFFFF) {
                    prm.is_null = true;
                    return;
                }
                prm.value = r.take(len, "value");
                return;
            }

            // LONGLEN (no text pointer in RPC parameters)
            case k_TEXTTYPE:
            case k_NTEXTTYPE:
            case k_IMAGETYPE: {
                prm.maxlen = r.u32le("TYPE_VARLEN (LONGLEN)");
                if (prm.type != k_IMAGETYPE) {
                    prm.has_collation = true;
                    for (auto & b : prm.collation) {
                        b = r.u8("COLLATION");
                    }
                }
                const auto len = r.u32le("value length (LONGLEN)");
                if (len == 0xFFFFFFFF) {
                    prm.is_null = true;
                    return;
                }
                prm.value = r.take(len, "value");
                return;
            }
            default:
                throw truncated("RPC parameter with a type that is not a TDS 7.1 type: 0x" +
                                hex(bytes{prm.type}));
        }
    }

    /**
     * Decode an RPC request payload in the TDS 7.1 layout:
     * RPCReqBatch *(BatchFlag RPCReqBatch), no ALL_HEADERS
     */
    inline rpc_request decode_rpc_71(const bytes & p) {
        rpc_request req;
        reader r(p);
        while (true) {
            rpc_batch b;
            const auto namelen = r.u16le("NameLenProcID");
            if (namelen == 0xFFFF) {
                b.by_id   = true;
                b.proc_id = r.u16le("ProcID");
            }
            else {
                b.proc_name = r.ucs2(namelen, "ProcName");
            }
            b.option_flags = r.u16le("OptionFlags");
            // Parameters until the end of the payload or a batch separator.
            // A parameter starts with a B_VARCHAR name, whose length byte
            // is never 0x80 or above in practice (names are short), so a
            // byte >= 0x80 here is a separator.
            while (r.remaining() > 0) {
                const auto next = r.buf [r.pos];
                if (next == 0x80 || next == 0xFF || next == 0xFE) {
                    break;
                }
                rpc_param prm;
                prm.name   = r.b_varchar("ParamName");
                prm.status = r.u8("StatusFlags");
                read_param_type_and_value(r, prm);
                b.params.push_back(std::move(prm));
            }
            req.batches.push_back(std::move(b));
            if (r.remaining() == 0) {
                break;
            }
            req.separators.push_back(r.u8("BatchFlag"));
        }
        return req;
    }

} // namespace tds71

#endif
