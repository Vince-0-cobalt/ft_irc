#include "Channel.hpp"

// =============================================================================
// Classe Channel - Représente un canal IRC
// =============================================================================

/*
** Constructeur. Initialise un canal avec tous les modes désactivés.
*/
Channel::Channel(const std::string &name)
	: _name(name),
	  _mode_i(false), _mode_t(false), _mode_k(false), _mode_l(false),
	  _limit(0)
{
}

const std::string &Channel::name() const { return _name; }

bool Channel::hasMember(int fd) const { return _members.count(fd) != 0; }
void Channel::addMember(int fd) { _members.insert(fd); }
void Channel::removeMember(int fd)
{
	_members.erase(fd);
	_ops.erase(fd);
}
const std::set<int> &Channel::members() const { return _members; }

// Gestion des opérateurs (préfixe @ dans NAMES)
bool Channel::isOp(int fd) const { return _ops.count(fd) != 0; }
void Channel::addOp(int fd) { _ops.insert(fd); }
void Channel::removeOp(int fd) { _ops.erase(fd); }

bool Channel::isInvited(const std::string &nick) const { return _invited.count(nick) != 0; }
void Channel::invite(const std::string &nick) { _invited.insert(nick); }
void Channel::uninvite(const std::string &nick) { _invited.erase(nick); }

const std::string &Channel::topic() const { return _topic; }
void Channel::setTopic(const std::string &topic) { _topic = topic; }

bool Channel::inviteOnly() const { return _mode_i; }
bool Channel::topicOpOnly() const { return _mode_t; }
bool Channel::hasKey() const { return _mode_k; }
bool Channel::hasLimit() const { return _mode_l; }

const std::string &Channel::key() const { return _key; }
int Channel::limit() const { return _limit; }

void Channel::setInviteOnly(bool v) { _mode_i = v; }
void Channel::setTopicOpOnly(bool v) { _mode_t = v; }

void Channel::setKey(const std::string &k)
{
	if (k.empty())
	{
		_mode_k = false;
		_key.clear();
	}
	else
	{
		_mode_k = true;
		_key = k;
	}
}

void Channel::setLimit(int l)
{
	if (l <= 0)
	{
		_mode_l = false;
		_limit = 0;
	}
	else
	{
		_mode_l = true;
		_limit = l;
	}
}

/*
** Retourne les modes actifs sous forme de chaîne (ex: "+itk").
*/
std::string Channel::modesString() const
{
	std::string m = "+";
	if (_mode_i) m += "i";
	if (_mode_t) m += "t";
	if (_mode_k) m += "k";
	if (_mode_l) m += "l";
	if (m == "+") m.clear();
	return m;
}
