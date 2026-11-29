#pragma once

#include <string>
#include <set>

class Client
{
public:
	Client();
	Client(int fd, const std::string &ip, const std::string &host);

	int fd() const;

	const std::string &ip() const;
	const std::string &host() const;

	const std::string &nick() const;
	const std::string &user() const;
	const std::string &realname() const;

	bool hasPass() const;
	bool isRegistered() const;

	void setPassOk(bool ok);
	void setNick(const std::string &n);
	void setUser(const std::string &u, const std::string &real);

	std::string prefix() const; // nick!user@host
	std::string displayName() const; // nick ou *

	// buffers
	std::string &inbuf();
	std::string &outbuf();

	// channels membership (names)
	std::set<std::string> &channels();
	const std::set<std::string> &channels() const;

private:
	int _fd;
	std::string _ip;
	std::string _host;

	bool _passOk;
	bool _hasNick;
	bool _hasUser;

	std::string _nick;
	std::string _user;
	std::string _realname;

	std::string _inbuf;
	std::string _outbuf;

	std::set<std::string> _channels;
};
