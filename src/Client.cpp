#include "Client.hpp"

// =============================================================================
// Classe Client - Représente un utilisateur connecté au serveur IRC
// =============================================================================

/*
** Constructeur par défaut (utilisé par std::map).
*/
Client::Client() : _fd(-1), _passOk(false), _hasNick(false), _hasUser(false) {}

/*
** Constructeur principal.
** fd: file descriptor du socket client
** ip: adresse IP du client
** host: hostname résolu (peut être vide)
*/
Client::Client(int fd, const std::string &ip, const std::string &host)
	: _fd(fd), _ip(ip), _host(host), _passOk(false), _hasNick(false), _hasUser(false) {}

int Client::fd() const { return _fd; }

const std::string &Client::ip() const { return _ip; }
const std::string &Client::host() const { return _host; }

const std::string &Client::nick() const { return _nick; }
const std::string &Client::user() const { return _user; }
const std::string &Client::realname() const { return _realname; }

bool Client::hasPass() const { return _passOk; }

/*
** Un client est enregistré quand PASS, NICK et USER ont été validés.
*/
bool Client::isRegistered() const
{
	return _passOk && _hasNick && _hasUser;
}

void Client::setPassOk(bool ok) { _passOk = ok; }

void Client::setNick(const std::string &n)
{
	_nick = n;
	_hasNick = !_nick.empty();
}

void Client::setUser(const std::string &u, const std::string &real)
{
	_user = u;
	_realname = real;
	_hasUser = !_user.empty();
}

/*
** Retourne le préfixe IRC du client: nick!user@host
** Utilisé comme source dans les messages envoyés aux autres clients.
*/
std::string Client::prefix() const
{
	std::string n = _nick.empty() ? "*" : _nick;
	std::string u = _user.empty() ? "unknown" : _user;
	std::string h = _host.empty() ? _ip : _host;
	return n + "!" + u + "@" + h;
}

std::string Client::displayName() const
{
	return _nick.empty() ? "*" : _nick;
}

std::string &Client::inbuf() { return _inbuf; }
std::string &Client::outbuf() { return _outbuf; }

std::set<std::string> &Client::channels() { return _channels; }
const std::set<std::string> &Client::channels() const { return _channels; }
