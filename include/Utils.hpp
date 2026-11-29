#pragma once

#include <string>
#include <vector>
#include <sstream>

namespace Utils
{
	std::string trim(const std::string &s);
	std::string toUpper(const std::string &s);
	std::vector<std::string> splitWS(const std::string &s);
	bool isValidNick(const std::string &nick);
	std::string itoa(int n);
}
