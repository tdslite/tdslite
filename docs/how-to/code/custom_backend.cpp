/**
 * ____________________________________________________
 * The skeleton backend of the "Write a network backend"
 * how-to guide (docs/how-to/custom-backend.md).
 *
 * my_transport_* stand for the functions of your own
 * network stack. CI compiles this file (without linking)
 * to keep the guide in sync with the library.
 *
 * SPDX-License-Identifier:    MIT
 * ____________________________________________________
 */

// --8<-- [start:transport]
// Your network stack. Each returns a negative value on error.
int my_transport_open(const char * host, unsigned short port);
int my_transport_write(const unsigned char * data, unsigned long len);
int my_transport_read(unsigned char * data, unsigned long len); // blocks until len bytes arrive
void my_transport_close();
// --8<-- [end:transport]

// --8<-- [start:backend]
#include <tdslite/tdslite.hpp>
#include <tdslite-net/base/network_io_base.hpp>

namespace my {

    struct netimpl : public tdsl::net::network_io_base<netimpl> {
        using network_io_result = typename network_io_base<netimpl>::network_io_result;

        // The caller supplies the network buffer
        template <tdsl::uint32_t N>
        explicit netimpl(tdsl::uint8_t (&buf) [N]) noexcept {
            this->network_buffer = tdsl::tdsl_buffer_object{buf};
        }

        // Connect to target:port. Called by driver.connect().
        template <typename T>
        tdsl::expected<tdsl::traits::true_type, int> do_connect(T target,
                                                                tdsl::uint16_t port) noexcept {
            do_disconnect();
            this->network_buffer.get_writer()->reset();

            // target can be a flash, wide or plain string: copy it out
            char host [256] = {};
            tdsl::size_t n  = 0;
            for (auto c : target) {
                if (c == 0 || n == sizeof(host) - 1) {
                    break;
                }
                host [n++] = static_cast<char>(c);
            }

            if (my_transport_open(host, port) < 0) {
                return tdsl::unexpected(-1);
            }
            connected = true;
            return tdsl::traits::true_type{};
        }

        tdsl::int32_t do_disconnect() noexcept {
            if (connected) {
                my_transport_close();
                connected = false;
            }
            return 0;
        }

        // Send one TDS packet: its 8-byte header, then its data. The driver
        // puts the header directly in front of the data, so as_packet()
        // joins them into one block for a single write.
        tdsl::int32_t do_send(tdsl::byte_view header, tdsl::byte_view message) noexcept {
            if (not connected) {
                return -1;
            }
            const auto packet = this->as_packet(header, message);
            const bool ok =
                packet.size_bytes()
                    ? my_transport_write(packet.data(), packet.size_bytes()) >= 0
                    : (my_transport_write(header.data(), header.size_bytes()) >= 0 &&
                       my_transport_write(message.data(), message.size_bytes()) >= 0);
            if (not ok) {
                do_disconnect();
                return -1;
            }
            return 0;
        }

        // Receive exactly `amount` bytes into dst
        network_io_result do_recv(tdsl::uint32_t amount, tdsl::byte_span dst) noexcept {
            if (amount > dst.size_bytes() || not connected) {
                return tdsl::unexpected(-1);
            }
            if (my_transport_read(dst.data(), amount) < 0) {
                do_disconnect();
                return tdsl::unexpected(-2);
            }
            return amount;
        }

        // Receive exactly `amount` bytes into the free space of the network buffer
        network_io_result do_recv(tdsl::uint32_t amount) noexcept {
            auto writer = this->network_buffer.get_writer();
            if (amount > writer->remaining_bytes()) {
                return tdsl::unexpected(-3);
            }
            auto result = do_recv(amount, writer->free_span());
            if (result) {
                writer->advance(static_cast<tdsl::int32_t>(amount));
            }
            return result;
        }

    private:
        bool connected = {false};
    };

    using driver = tdsl::driver<netimpl>;
} // namespace my
// --8<-- [end:backend]

// --8<-- [start:usage]
static tdsl::uint8_t net_buf [2048] = {};
static my::driver driver{net_buf};

int run() {
    my::driver::connection_parameters params;
    params.server_name = "192.168.1.10";
    params.user_name   = "sa";
    params.password    = "<password>";
    if (not(driver.connect(params) == my::driver::e_driver_error_code::success)) {
        return 1;
    }
    return driver.execute_query("SELECT 1") ? 0 : 1;
}
// --8<-- [end:usage]
