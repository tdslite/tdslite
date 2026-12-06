/**
 * ____________________________________________________
 *
 * @file   tdsl_tds_procedure_id.hpp
 * @author mkg <me@mustafagilor.com>
 * @date   23.05.2022
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

#ifndef TDSL_DETAIL_TDS_PROCEDURE_ID_HPP
#define TDSL_DETAIL_TDS_PROCEDURE_ID_HPP

#include <tdslite/util/tdsl_inttypes.hpp>

namespace tdsl { namespace detail {

    // --------------------------------------------------------------------------------

    enum class e_proc_id : tdsl::uint8_t
    {
        sp_cursor         = 1,
        sp_cursoropen     = 2,
        sp_cursorprepare  = 3,
        sp_cursorexecute  = 4,
        sp_cursorprepexec = 5,
        sp_cursorfetch    = 7,
        sp_cursoroption   = 8,
        sp_cursorclose    = 9,
        sp_executesql     = 10,
        sp_prepare        = 11,
        sp_execute        = 12,
        sp_prepexec       = 13,
        sp_prepexecrpc    = 14,
        sp_unprepare      = 15
    };

    // --------------------------------------------------------------------------------

    enum class e_rpc_mode : tdsl::uint8_t
    {
        executesql = static_cast<tdsl::uint8_t>(e_proc_id::sp_executesql),
        prepexec   = static_cast<tdsl::uint8_t>(e_proc_id::sp_prepexec),
    };

    // --------------------------------------------------------------------------------

    enum class e_rpc_error_code : tdsl::uint8_t
    {
        invalid_mode      = 1,
        // The request does not fit into the network buffer, or its
        // command or parameter declarations are longer than 4000
        // characters. Nothing is sent to the server.
        request_too_large = 2,
        // The response could not be processed completely (e.g. it
        // contained malformed data or an unsupported column type,
        // or memory allocation failed).
        invalid_response  = 3,
        // The server reported an error while executing the request.
        // The error message(s) are delivered to the info callback.
        server_error      = 4,
        // Sending the request or receiving the response failed
        // (e.g. the connection is lost). The request might or
        // might not have been executed.
        network_error     = 5,
        // A parameter has an unsupported type (e.g. DECIMAL, TEXT),
        // or an invalid size. Nothing is sent to the server.
        invalid_parameter = 6,
        // The response has an item (e.g. a row, the column metadata or a
        // message) larger than the network buffer. The server ran the
        // request (running it again would end the same way). The
        // connection is closed: reconnect.
        response_too_large = 7,
        // The driver was called from one of its own callbacks (e.g. the
        // row callback), while another request is running. Nothing is
        // sent; the running request is not affected.
        busy = 8,
    };
}} // namespace tdsl::detail

#endif
