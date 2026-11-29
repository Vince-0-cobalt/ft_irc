#include "Utils.hpp"
#include <cctype>

// =============================================================================
// Fonctions utilitaires
// =============================================================================

namespace Utils
{

/*
** Supprime les espaces en début et fin de chaîne.
*/
std::string trim(const std::string &s)
{
		size_t start = 0;
		while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])))
			++start;

		if (start == s.size())
			return "";

		size_t end = s.size() - 1;
		while (end > start && std::isspace(static_cast<unsigned char>(s[end])))
			--end;

		return s.substr(start, end - start + 1);
	}

	/*
	** Convertit une chaîne en majuscules.
	*/
	std::string toUpper(const std::string &s)
	{
		std::string out = s;
		for (size_t i = 0; i < out.size(); ++i)
			out[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[i])));
		return out;
	}

	/*
	** Découpe une chaîne sur les espaces.
	*/
	std::vector<std::string> splitWS(const std::string &s)
	{
		std::vector<std::string> out;
		std::stringstream ss(s);
		std::string token;
		while (ss >> token)
			out.push_back(token);
		return out;
	}

	/*
	** Valide un nickname selon RFC 1459.
	** Doit commencer par une lettre ou caractère spécial, max 30 caractères.
	** Caractères autorisés: a-z A-Z 0-9 - _ [ ] \ ` ^ { } |
	*/
	bool isValidNick(const std::string &nick)
	{
		if (nick.empty() || nick.size() > 30)
			return false;

		unsigned char c0 = static_cast<unsigned char>(nick[0]);
		if (!(std::isalpha(c0) || c0 == '_' || c0 == '[' || c0 == ']' ||
			  c0 == '\\' || c0 == '`' || c0 == '^' || c0 == '{' || c0 == '}' || c0 == '|'))
			return false;

		for (size_t i = 1; i < nick.size(); ++i)
		{
			unsigned char c = static_cast<unsigned char>(nick[i]);
			if (std::isalnum(c) || c == '-' || c == '_' || c == '[' || c == ']' ||
				c == '\\' || c == '`' || c == '^' || c == '{' || c == '}' || c == '|')
				continue;
			return false;
		}
		return true;
	}

	/*
	** Convertit un entier en chaîne (équivalent C++98 de std::to_string).
	*/
	std::string itoa(int n)
	{
		std::stringstream ss;
		ss << n;
		return ss.str();
	}
}
