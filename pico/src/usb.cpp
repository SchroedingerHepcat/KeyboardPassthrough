#include <array>
#include <tusb.h>

namespace
{
// TinyUSB example IDs for development firmware. Obtain a project-assigned
// VID/PID before distributing production hardware.
constexpr tusb_desc_device_t device{.bLength = sizeof(tusb_desc_device_t),
                                    .bDescriptorType = TUSB_DESC_DEVICE,
                                    .bcdUSB = 0x0200,
                                    .bDeviceClass = 0,
                                    .bDeviceSubClass = 0,
                                    .bDeviceProtocol = 0,
                                    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
                                    .idVendor = 0xcafe,
                                    .idProduct = 0x4011,
                                    .bcdDevice = 0x0001,
                                    .iManufacturer = 1,
                                    .iProduct = 2,
                                    .iSerialNumber = 0,
                                    .bNumConfigurations = 1};

// The shared wire Report has the same eight-byte layout as a USB boot
// keyboard report. Keep this descriptor and that layout in sync.
constexpr uint8_t report[] = {TUD_HID_REPORT_DESC_KEYBOARD()};
constexpr uint8_t configuration[] = {
    TUD_CONFIG_DESCRIPTOR(1, 1, 0, TUD_CONFIG_DESC_LEN + TUD_HID_DESC_LEN, 0,
                          100),
    TUD_HID_DESCRIPTOR(0, 0, HID_ITF_PROTOCOL_KEYBOARD, sizeof(report), 0x81, 8,
                       1)};
} // namespace

extern "C" const uint8_t *tud_descriptor_device_cb()
{
    return reinterpret_cast<const uint8_t *>(&device);
}

extern "C" const uint8_t *tud_descriptor_configuration_cb(uint8_t)
{
    return configuration;
}

extern "C" const uint8_t *tud_hid_descriptor_report_cb(uint8_t)
{
    return report;
}

extern "C" const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t)
{
    static std::array<uint16_t, 32> encoded;
    static constexpr const char *strings[] = {"", "KeyPass",
                                              "KeyPass Pico Keyboard"};
    if (index >= std::size(strings))
    {
        return nullptr;
    }
    std::size_t length = 0;
    if (index == 0)
    {
        encoded[++length] = 0x0409;
    }
    else
    {
        for (const char *c = strings[index]; *c; ++c)
        {
            encoded[++length] = static_cast<uint8_t>(*c);
        }
    }
    encoded[0] =
        static_cast<uint16_t>((TUSB_DESC_STRING << 8) | (2 * length + 2));
    return encoded.data();
}
