/**
 * @file DoctestMain.cpp
 * @brief Default main() for test executables.
 *
 * Kept apart from DoctestImpl.cpp so that a test file can define its own main():
 * the linker only takes this one from the static library when none exists.
 */
#include <doctest/doctest.h>

int main(int argc, char **argv)
{
    return doctest::Context(argc, argv).run();
}
