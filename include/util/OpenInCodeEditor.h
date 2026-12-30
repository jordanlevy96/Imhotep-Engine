/** @file OpenInCodeEditor.h Hands a file to the user's own code editor. */
#pragma once

#include <string>

/**
 * @brief Open a file in the code editor that is installed
 *
 * The first of these that works: the command in the environment variable IMHOTEP_CODE_EDITOR, Visual Studio Code, the
 * system's app for text files. macOS and Linux only.
 *
 * @return What happened, in a sentence for the user
 */
std::string OpenInCodeEditor(const std::string &path);
