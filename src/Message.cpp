#include "Message.hpp"
#include "Utils.hpp"

// =============================================================================
// Classe Message - Parser de messages IRC (RFC 1459)
// Format: [:prefix] COMMAND [params] [:trailing]
// =============================================================================

Message::Message() : _valid(false) {}

Message::Message(const std::string &rawLine) : _valid(false)
{
	parse(rawLine);
}

bool Message::valid() const { return _valid; }
const std::string &Message::raw() const { return _raw; }
const std::string &Message::prefix() const { return _prefix; }
const std::string &Message::command() const { return _command; }
const std::vector<std::string> &Message::params() const { return _params; }

/*
** Parse une ligne IRC selon RFC 1459.
** Extrait le préfixe optionnel, la commande et les paramètres.
** Le trailing parameter (précédé de :) peut contenir des espaces.
*/
void Message::parse(const std::string &line)
{
	_raw = line;
	_prefix.clear();
	_command.clear();
	_params.clear();
	_valid = false;

	std::string s = Utils::trim(line);
	if (s.empty())
		return;

	size_t pos = 0;

	// Prefix optionnel ":prefix "
	if (s[0] == ':')
	{
		size_t sp = s.find(' ');
		if (sp == std::string::npos)
			return;
		_prefix = s.substr(1, sp - 1);
		pos = sp + 1;
		while (pos < s.size() && s[pos] == ' ')
			pos++;
	}

	// Command
	size_t sp = s.find(' ', pos);
	if (sp == std::string::npos)
	{
		_command = s.substr(pos);
		_command = Utils::toUpper(_command);
		_valid = !_command.empty();
		return;
	}
	_command = s.substr(pos, sp - pos);
	_command = Utils::toUpper(_command);
	pos = sp + 1;

	// Params: avec trailing param ":...." (garde espaces)
	while (pos < s.size())
	{
		while (pos < s.size() && s[pos] == ' ')
			pos++;
		if (pos >= s.size())
			break;

		if (s[pos] == ':')
		{
			_params.push_back(s.substr(pos + 1));
			break;
		}
		size_t next = s.find(' ', pos);
		if (next == std::string::npos)
		{
			_params.push_back(s.substr(pos));
			break;
		}
		_params.push_back(s.substr(pos, next - pos));
		pos = next + 1;
	}

	_valid = !_command.empty();
}
