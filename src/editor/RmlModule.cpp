#include "editor/RmlDocument.hpp"

#ifdef _WIN32
#define VSB_MODULE_EXPORT __declspec(dllexport)
#else
#define VSB_MODULE_EXPORT __attribute__((visibility("default")))
#endif

extern "C" VSB_MODULE_EXPORT vsb::rml::Document* vsbCreateRmlDocument(vsb::rml::SystemHost* host, const char* root) {
    return new vsb::rml::ShellDocument(*host, root);
}
