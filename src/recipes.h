#pragma once
#include "engine.h"
std::vector<Recipe> parseRecipes(const std::string& text);
std::string builtInRecipes();               // recipes/recipes.tsv, put into the program by the build
