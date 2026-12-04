#include <keypass/endpoint.hpp>

#include <hardware/regs/uart.h>
#include <hardware/uart.h>
#include <hardware/watchdog.h>
#include <pico/stdlib.h>
#include <tusb.h>

namespace
{
using namespace keypass::wire;
Endpoint endpoint;
Decoder decoder;
Encoded response;
std::size_t written;
// GET_REPORT reflects the last report accepted by TinyUSB. A newer queued
// report must wait its turn because USB may still be sending a key press.
Report submitted;

bool available() { return tud_mounted() && !tud_suspended(); }

void uartTraffic(std::uint32_t now)
{
    auto *registers = uart_get_hw(uart0);
    if (registers->rsr)
    {
        registers->rsr = 0;
        decoder = {};
        endpoint.reset();
    }
    while (written < response.size && uart_is_writable(uart0))
    {
        registers->dr = response.bytes[written++];
    }
    // Reserve the response buffer until its last byte enters the UART.
    // Leave RX work for the next loop so USB and the watchdog keep running.
    if (written < response.size)
    {
        return;
    }
    for (unsigned i = 0; i < 64 && uart_is_readable(uart0); ++i)
    {
        const auto data = registers->dr;
        if (data & (UART_UARTDR_OE_BITS | UART_UARTDR_BE_BITS |
                    UART_UARTDR_PE_BITS | UART_UARTDR_FE_BITS))
        {
            decoder = {};
            endpoint.reset();
            continue;
        }
        const auto errors = decoder.errors();
        const auto frame = decoder.push(static_cast<std::uint8_t>(data));
        if (decoder.errors() != errors)
        {
            endpoint.reset();
        }
        if (frame)
        {
            if (const auto reply = endpoint.receive(*frame, now, available()))
            {
                response = encode(*reply);
                written = 0;
                break;
            }
        }
    }
}
} // namespace

extern "C" uint16_t tud_hid_get_report_cb(uint8_t, uint8_t,
                                          hid_report_type_t type,
                                          uint8_t *buffer, uint16_t size)
{
    if (type != HID_REPORT_TYPE_INPUT)
    {
        return 0;
    }
    std::size_t count = size < submitted.size() ? size : submitted.size();
    for (std::size_t i = 0; i < count; ++i)
    {
        buffer[i] = submitted[i];
    }
    return static_cast<uint16_t>(count);
}

extern "C" void tud_hid_set_report_cb(uint8_t, uint8_t, hid_report_type_t,
                                      const uint8_t *, uint16_t)
{
    // The host can set LED state. No physical LED output is wired.
}

extern "C" void tud_umount_cb()
{
    endpoint.reset();
    submitted = {};
}

extern "C" void tud_suspend_cb(bool)
{
    endpoint.reset();
    submitted = {};
}

int main()
{
    uart_init(uart0, KEYPASS_UART_BAUD);
    gpio_set_function(KEYPASS_UART_TX, GPIO_FUNC_UART);
    gpio_set_function(KEYPASS_UART_RX, GPIO_FUNC_UART);
    uart_set_fifo_enabled(uart0, true);
    tusb_init();
    endpoint.reset();
    watchdog_enable(1000, true);
    while (true)
    {
        // UART work stays bounded so a busy serial line cannot starve USB
        // servicing or delay the session timeout.
        tud_task();
        const auto now = to_ms_since_boot(get_absolute_time());
        endpoint.tick(now, available());
        uartTraffic(now);
        if (available() && tud_hid_ready())
        {
            if (const auto report = endpoint.nextReport())
            {
                if (tud_hid_report(0, report->data(), report->size()))
                {
                    submitted = *report;
                    endpoint.reportSubmitted();
                }
            }
        }
        watchdog_update();
        tight_loop_contents();
    }
}
