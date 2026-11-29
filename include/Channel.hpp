#pragma once

#include <string>
#include <set>
#include <map>

class Channel
{
public:
	explicit Channel(const std::string &name);

	const std::string &name() const;

	// members are client fds
	bool hasMember(int fd) const;
	void addMember(int fd);
	void removeMember(int fd);
	const std::set<int> &members() const;

	// ops are client fds
	bool isOp(int fd) const;
	void addOp(int fd);
	void removeOp(int fd);

	// invitations are nicks
	bool isInvited(const std::string &nick) const;
	void invite(const std::string &nick);
	void uninvite(const std::string &nick);

	// topic
	const std::string &topic() const;
	void setTopic(const std::string &topic);

	// modes
	bool inviteOnly() const;
	bool topicOpOnly() const;
	bool hasKey() const;
	bool hasLimit() const;

	const std::string &key() const;
	int limit() const;

	void setInviteOnly(bool v);
	void setTopicOpOnly(bool v);
	void setKey(const std::string &k); // empty => remove
	void setLimit(int l);             // <=0 => remove

	std::string modesString() const; // e.g. "+itkl"

private:
	std::string _name;
	std::set<int> _members;
	std::set<int> _ops;
	std::set<std::string> _invited;

	std::string _topic;

	bool _mode_i;
	bool _mode_t;
	bool _mode_k;
	bool _mode_l;

	std::string _key;
	int _limit;
};
