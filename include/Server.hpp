#pragma once

#include <string>
#include <map>
#include <vector>
#include <poll.h>

#include "Client.hpp"
#include "Channel.hpp"
#include "Message.hpp"

class Server
{
public:
	Server(const std::string &port, const std::string &password);
	~Server();

	void run();

private:
	Server(const Server &);
	Server &operator=(const Server &);

	std::string _port;
	std::string _password;
	std::string _servername;

	int _listenFd;
	bool _running;

	std::map<int, Client> _clients;                 // fd -> Client
	std::map<std::string, Channel> _channels;       // name -> Channel
	std::map<std::string, int> _nickToFd;           // nick -> fd

	// poll data
	std::vector<struct pollfd> _pfds;

	// setup
	void setupListenSocket();
	void setNonBlocking(int fd);
	void buildPollFds();

	// loop
	void acceptNewClient();
	void handleClientRead(int fd);
	void handleClientWrite(int fd);
	void disconnectClient(int fd, const std::string &reason);

	// parsing
	void processClientBuffer(int fd);
	void processLine(int fd, const std::string &line);

	// commands
	void cmdPASS(int fd, const Message &msg);
	void cmdNICK(int fd, const Message &msg);
	void cmdUSER(int fd, const Message &msg);
	void cmdPING(int fd, const Message &msg);
	void cmdCAP(int fd, const Message &msg);
	void cmdQUIT(int fd, const Message &msg);

	void cmdJOIN(int fd, const Message &msg);
	void cmdPART(int fd, const Message &msg);
	void cmdNAMES(int fd, const Message &msg);
	void cmdPRIVMSG(int fd, const Message &msg);
	void cmdKICK(int fd, const Message &msg);
	void cmdINVITE(int fd, const Message &msg);
	void cmdTOPIC(int fd, const Message &msg);
	void cmdMODE(int fd, const Message &msg);

	// helpers
	bool ensureRegistered(int fd, const std::string &cmdName);
	void tryRegisterWelcome(int fd);

	bool isChannelName(const std::string &s) const;
	bool channelExists(const std::string &name) const;

	Client *getClientByNick(const std::string &nick);

	void sendRaw(int fd, const std::string &line);
	void sendNumeric(int fd, int code, const std::string &target, const std::string &text);
	void sendFromServer(int fd, const std::string &cmdLine);
	void broadcastToChannel(const std::string &chan, const std::string &line, int exceptFd);

	void joinChannel(int fd, const std::string &chan, const std::string &key);
	void partChannel(int fd, const std::string &chan, const std::string &reason);
	void partAllChannels(int fd, const std::string &reason);
	void sendNamesReply(int fd, const std::string &chan);

	// errors
	std::string safeDisplayName(int fd);
	void errNeedMoreParams(int fd, const std::string &cmd);
	void errNoSuchNick(int fd, const std::string &nick);
	void errNoSuchChannel(int fd, const std::string &chan);
	void errNotOnChannel(int fd, const std::string &chan);
	void errChanOpNeeded(int fd, const std::string &chan);

	// formatting
	std::string code3(int n) const;
};
