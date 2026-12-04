#include "loader/PackLoader.hpp"

#include <thread>

__attribute__((constructor)) static void onLibraryLoad() {
    std::thread([]() {
        javapack::loader::PackLoader::instance().start();
    }).detach();
}
