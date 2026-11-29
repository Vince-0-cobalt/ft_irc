#pragma once

#include <string>
#include <vector>

class Message
{
public:
	Message();
	explicit Message(const std::string &rawLine);

	bool valid() const;

	const std::string &raw() const;
	const std::string &prefix() const;
	const std::string &command() const;
	const std::vector<std::string> &params() const;

private:
	bool _valid;
	std::string _raw;
	std::string _prefix;
	std::string _command;
	std::vector<std::string> _params;

	void parse(const std::string &line);
};
