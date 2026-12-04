#include <keypass/client.hpp>
#include <pybind11/pybind11.h>

namespace py = pybind11;

PYBIND11_MODULE(keypass, module)
{
    using namespace keypass;
    const auto json = py::module_::import("json").attr("loads");
    py::register_exception<ControlError>(module, "ControlError");
    py::class_<Client>(module, "Client")
        .def(py::init<std::string>(),
             py::arg("socket") = "/run/keypass/control.sock")
        .def("local", [](const Client &client) { client.setMode(Mode::Local); })
        .def("remote",
             [](const Client &client) { client.setMode(Mode::Remote); })
        .def("toggle", &Client::toggle)
        .def("status", [json](const Client &client)
             { return json(client.getStatus().json); })
        .def("devices",
             [json](const Client &client) { return json(client.devices()); })
        .def("serial_devices", [json](const Client &client)
             { return json(client.serialDevices()); })
        .def("serial_status", [json](const Client &client)
             { return json(client.serialStatus()); })
        .def("firmware_version", &Client::firmwareVersion)
        .def("config", &Client::config)
        .def("reload", &Client::reload)
        .def("set_shortcut", &Client::setShortcut);
}
