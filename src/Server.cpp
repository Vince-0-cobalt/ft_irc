#include "Server.hpp"
#include "Utils.hpp"

#include <iostream>
#include <cstring>
#include <cerrno>
#include <cstdlib>

#include <sys/types.h>
#include <sys/socket.h>
#include <netdb.h>
#include <unistd.h>
#include <fcntl.h>

// =============================================================================
// CONSTRUCTION / DESTRUCTION
// =============================================================================

/*
** Constructeur du serveur IRC.
** Initialise le port, le mot de passe et le nom du serveur,
** puis configure le socket d'écoute.
*/
Server::Server(const std::string &port, const std::string &password)
	: _port(port),
	  _password(password),
	  _servername("ircserv"),
	  _listenFd(-1),
	  _running(true)
{
	setupListenSocket();
}

/*
** Destructeur du serveur.
** Ferme toutes les connexions clients et le socket d'écoute.
*/
Server::~Server()
{
	_running = false;
	for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it)
	{
		::close(it->first);
	}
	_clients.clear();

	if (_listenFd != -1)
		::close(_listenFd);
}

// =============================================================================
// CONFIGURATION RESEAU
// =============================================================================

/*
** Configure un file descriptor en mode non-bloquant.
** Permet au serveur de gérer plusieurs clients sans bloquer sur recv/send.
*/
void Server::setNonBlocking(int fd)
{
	// F_SETFL: modifie les flags du fd, O_NONBLOCK: opérations non-bloquantes
	if (fcntl(fd, F_SETFL, O_NONBLOCK) == -1)
		throw std::runtime_error("fcntl(O_NONBLOCK) failed");
}

/*
** Configure le socket d'écoute du serveur.
** Utilise getaddrinfo pour supporter IPv4 et IPv6.
** Bind sur le port spécifié et commence à écouter les connexions.
*/
void Server::setupListenSocket()
{
	struct addrinfo hints;
	std::memset(&hints, 0, sizeof(hints));
	hints.ai_family = AF_UNSPEC;     // AF_UNSPEC: accepte IPv4 ou IPv6
	hints.ai_socktype = SOCK_STREAM; // SOCK_STREAM: TCP
	hints.ai_flags = AI_PASSIVE;     // AI_PASSIVE: bind sur toutes les interfaces

	struct addrinfo *res = NULL;
	int rc = getaddrinfo(NULL, _port.c_str(), &hints, &res);
	if (rc != 0 || !res)
		throw std::runtime_error("getaddrinfo failed");

	int fd = -1;
	for (struct addrinfo *p = res; p; p = p->ai_next)
	{
		fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
		if (fd == -1)
			continue;

		// SO_REUSEADDR: permet de réutiliser le port immédiatement après fermeture
		int yes = 1;
		if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) == -1)
		{
			::close(fd);
			fd = -1;
			continue;
		}

		if (bind(fd, p->ai_addr, p->ai_addrlen) == -1)
		{
			::close(fd);
			fd = -1;
			continue;
		}

		if (listen(fd, 128) == -1)
		{
			::close(fd);
			fd = -1;
			continue;
		}

		_listenFd = fd;
		break;
	}

	freeaddrinfo(res);

	if (_listenFd == -1)
		throw std::runtime_error("Could not bind/listen on port");

	setNonBlocking(_listenFd);

	std::cerr << "[ircserv] listening on port " << _port << std::endl;
}

// =============================================================================
// BOUCLE PRINCIPALE
// =============================================================================

/*
** Reconstruit le tableau de pollfd pour poll().
** Inclut le socket d'écoute et tous les sockets clients.
** POLLOUT est ajouté si le client a des données en attente d'envoi.
*/
void Server::buildPollFds()
{
	_pfds.clear();

	// listen fd
	struct pollfd p;
	p.fd = _listenFd;
	p.events = POLLIN;
	p.revents = 0;
	_pfds.push_back(p);

	// client fds
	for (std::map<int, Client>::iterator it = _clients.begin(); it != _clients.end(); ++it)
	{
		struct pollfd c;
		c.fd = it->first;
		c.events = POLLIN;
		if (!it->second.outbuf().empty())
			c.events |= POLLOUT;
		c.revents = 0;
		_pfds.push_back(c);
	}
}

/*
** Boucle principale du serveur.
** Utilise poll() pour multiplexer les I/O sur tous les sockets.
** Gère les nouvelles connexions, lectures et écritures.
*/
void Server::run()
{
	while (_running)
	{
		buildPollFds();

		// poll: attend des événements sur les fds, timeout 1000ms
		int rc = poll(&_pfds[0], _pfds.size(), 1000);
		if (rc < 0)
		{
			if (errno == EINTR)
				continue;
			throw std::runtime_error("poll failed");
		}
		if (rc == 0)
			continue;

		// index 0: listen fd
		if (_pfds[0].revents & POLLIN)
			acceptNewClient();

		// clients
		for (size_t i = 1; i < _pfds.size(); i++)
		{
			int fd = _pfds[i].fd;
			short re = _pfds[i].revents;

			// POLLHUP: déconnexion, POLLERR: erreur, POLLNVAL: fd invalide
		if (re & (POLLHUP | POLLERR | POLLNVAL))
			{
				disconnectClient(fd, "Connection closed");
				continue;
			}
			if (re & POLLIN)
				handleClientRead(fd);

			// client may have been disconnected during read
			if (_clients.find(fd) == _clients.end())
				continue;

			if (re & POLLOUT)
				handleClientWrite(fd);
		}
	}
}

// =============================================================================
// GESTION DES CLIENTS
// =============================================================================

/*
** Accepte les nouvelles connexions entrantes.
** Récupère l'IP et le hostname du client, puis envoie un message de bienvenue.
*/
void Server::acceptNewClient()
{
	while (true)
	{
		struct sockaddr_storage ss;
		socklen_t slen = sizeof(ss);
		int cfd = accept(_listenFd, (struct sockaddr *)&ss, &slen);
		if (cfd == -1)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				break;
			std::cerr << "[ircserv] accept error: " << std::strerror(errno) << std::endl;
			break;
		}

		setNonBlocking(cfd);

		// get ip/host
		char host[NI_MAXHOST];
		char serv[NI_MAXSERV];
		std::memset(host, 0, sizeof(host));
		std::memset(serv, 0, sizeof(serv));

		std::string ip = "unknown";
		std::string hostname = "";

		// NI_NUMERICHOST: retourne l'IP en format numérique (ex: "127.0.0.1")
		if (getnameinfo((struct sockaddr *)&ss, slen, host, sizeof(host), serv, sizeof(serv),
						NI_NUMERICHOST) == 0)
		{
			ip = host;
		}
		// Sans flag: tente une résolution DNS inverse pour obtenir le hostname
		if (getnameinfo((struct sockaddr *)&ss, slen, host, sizeof(host), serv, sizeof(serv), 0) == 0)
		{
			hostname = host;
		}

		_clients.insert(std::make_pair(cfd, Client(cfd, ip, hostname)));

		std::cerr << "[ircserv] Client connected: fd=" << cfd << " ip=" << ip;
		if (!hostname.empty() && hostname != ip)
			std::cerr << " (" << hostname << ")";
		std::cerr << std::endl;

		// Optional greeting (certain clients like it)
		sendFromServer(cfd, "NOTICE * :Welcome! Authenticate with PASS <password>, then NICK/USER.");
	}
}

/*
** Lit les données entrantes d'un client.
** Accumule dans le buffer d'entrée et traite les messages complets.
*/
void Server::handleClientRead(int fd)
{
	char buf[4096];
	while (true)
	{
		// Safety check - client must still exist
		if (_clients.find(fd) == _clients.end())
			return;

		ssize_t n = recv(fd, buf, sizeof(buf), 0);
		if (n > 0)
		{
			_clients[fd].inbuf().append(buf, (size_t)n);
			processClientBuffer(fd);
			continue;
		}
		if (n == 0)
		{
			disconnectClient(fd, "Client closed connection");
			return;
		}
		if (n < 0)
		{
			// EAGAIN/EWOULDBLOCK: pas de données disponibles (normal en non-bloquant)
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				return;
			disconnectClient(fd, std::string("Recv error: ") + std::strerror(errno));
			return;
		}
	}
}

/*
** Envoie les données en attente dans le buffer de sortie du client.
** Appelé quand poll() indique que le socket est prêt en écriture.
*/
void Server::handleClientWrite(int fd)
{
	std::string &out = _clients[fd].outbuf();
	while (!out.empty())
	{
		ssize_t n = send(fd, out.c_str(), out.size(), 0);
		if (n > 0)
		{
			out.erase(0, (size_t)n);
			continue;
		}
		if (n < 0)
		{
			if (errno == EAGAIN || errno == EWOULDBLOCK)
				return;
			disconnectClient(fd, std::string("Send error: ") + std::strerror(errno));
			return;
		}
	}
}

/*
** Déconnecte un client proprement.
** Envoie QUIT aux autres utilisateurs, vide le buffer de sortie,
** puis ferme le socket.
*/
void Server::disconnectClient(int fd, const std::string &reason)
{
	std::map<int, Client>::iterator it = _clients.find(fd);
	if (it == _clients.end())
		return;

	std::string nick = it->second.nick();
	std::string ip = it->second.ip();
	std::cerr << "[ircserv] Client disconnected: fd=" << fd;
	if (!nick.empty())
		std::cerr << " nick=" << nick;
	std::cerr << " ip=" << ip << " reason=\"" << reason << "\"" << std::endl;

	// broadcast QUIT to all channels the user was in
	partAllChannels(fd, reason);

	// remove nick map
	if (!it->second.nick().empty())
		_nickToFd.erase(it->second.nick());

	// Flush pending output before closing (RFC 1459 - ERROR message on QUIT)
	std::string &out = it->second.outbuf();
	while (!out.empty())
	{
		ssize_t n = send(fd, out.c_str(), out.size(), 0);
		if (n <= 0)
			break;
		out.erase(0, (size_t)n);
	}

	::close(fd);
	_clients.erase(fd);
}

// =============================================================================
// PARSING DES MESSAGES
// =============================================================================

/*
** Traite le buffer d'entrée d'un client.
** Extrait les lignes complètes (terminées par \n) et les parse.
** Protège contre les messages trop longs (RFC 1459: max 512 octets).
*/
void Server::processClientBuffer(int fd)
{
	// RFC 1459: max message length is 512 bytes (including CRLF)
	// Also limit buffer size to prevent memory exhaustion
	static const size_t MAX_MSG_LEN = 512;
	static const size_t MAX_BUFFER_SIZE = 8192;

	// Safety check - client must exist
	if (_clients.find(fd) == _clients.end())
		return;

	std::string &in = _clients[fd].inbuf();

	// Prevent buffer overflow attacks
	if (in.size() > MAX_BUFFER_SIZE)
	{
		disconnectClient(fd, "Input buffer overflow");
		return;
	}

	// accept \r\n or \n
	while (true)
	{
		// Client may have been disconnected by a command (e.g., QUIT)
		if (_clients.find(fd) == _clients.end())
			return;

		std::string &inbuf = _clients[fd].inbuf();
		size_t pos = inbuf.find('\n');
		if (pos == std::string::npos)
		{
			// If no newline but buffer too long, truncate or disconnect
			if (inbuf.size() > MAX_MSG_LEN)
			{
				// Discard the oversized partial message
				inbuf.clear();
				sendNumeric(fd, 417, _clients[fd].displayName(), ":Input line was too long");
			}
			break;
		}

		std::string line = inbuf.substr(0, pos);
		inbuf.erase(0, pos + 1);

		// strip \r
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);

		// Enforce max message length (510 chars + CRLF = 512)
		if (line.size() > MAX_MSG_LEN - 2)
			line = line.substr(0, MAX_MSG_LEN - 2);

		line = Utils::trim(line);
		if (!line.empty())
			processLine(fd, line);
	}
}

/*
** Dispatch une ligne de commande IRC vers le handler approprié.
** Certaines commandes (CAP, PING, QUIT) sont autorisées avant l'enregistrement.
*/
void Server::processLine(int fd, const std::string &line)
{
	Message msg(line);
	if (!msg.valid())
		return;

	const std::string &cmd = msg.command();

	// Allow CAP/PING/QUIT even before registration
	if (cmd == "CAP") { cmdCAP(fd, msg); return; }
	if (cmd == "PING") { cmdPING(fd, msg); return; }
	if (cmd == "QUIT") { cmdQUIT(fd, msg); return; }

	if (cmd == "PASS") { cmdPASS(fd, msg); return; }
	if (cmd == "NICK") { cmdNICK(fd, msg); return; }
	if (cmd == "USER") { cmdUSER(fd, msg); return; }

	// After registration required
	if (!ensureRegistered(fd, cmd))
		return;

	if (cmd == "JOIN") { cmdJOIN(fd, msg); return; }
	if (cmd == "PART") { cmdPART(fd, msg); return; }
	if (cmd == "NAMES") { cmdNAMES(fd, msg); return; }
	if (cmd == "PRIVMSG") { cmdPRIVMSG(fd, msg); return; }
	if (cmd == "KICK") { cmdKICK(fd, msg); return; }
	if (cmd == "INVITE") { cmdINVITE(fd, msg); return; }
	if (cmd == "TOPIC") { cmdTOPIC(fd, msg); return; }
	if (cmd == "MODE") { cmdMODE(fd, msg); return; }

	// Unknown command
	sendNumeric(fd, 421, safeDisplayName(fd), cmd + " :Unknown command");
}

/*
** Vérifie qu'un client est enregistré (PASS + NICK + USER complétés).
** Envoie ERR_NOTREGISTERED (451) si ce n'est pas le cas.
*/
bool Server::ensureRegistered(int fd, const std::string &cmdName)
{
	std::map<int, Client>::iterator it = _clients.find(fd);
	if (it == _clients.end())
		return false;
	if (it->second.isRegistered())
		return true;
	sendNumeric(fd, 451, "*", cmdName + " :You have not registered");
	return false;
}

/*
** Envoie les messages de bienvenue si le client vient de terminer son enregistrement.
** RPL_WELCOME (001), RPL_YOURHOST (002), RPL_CREATED (003), RPL_MYINFO (004).
*/
void Server::tryRegisterWelcome(int fd)
{
	Client &c = _clients[fd];
	if (!c.isRegistered())
		return;

	std::cerr << "[ircserv] Client registered: fd=" << fd << " nick=" << c.nick()
			  << " user=" << c.user() << std::endl;

	// Welcome numerics (minimum for clients)
	sendNumeric(fd, 001, c.nick(), ":Welcome to the Internet Relay Network " + c.prefix());
	sendNumeric(fd, 002, c.nick(), ":Your host is " + _servername + ", running version 1.0");
	sendNumeric(fd, 003, c.nick(), ":This server was created for ft_irc");
	// RPL_MYINFO: <servername> <version> <user modes> <channel modes>
	// User modes: none supported, Channel modes: i t k l o
	sendNumeric(fd, 004, c.nick(), _servername + " 1.0 o itklo");

	// No MOTD configured - send ERR_NOMOTD (422)
	sendNumeric(fd, 422, c.nick(), ":MOTD File is missing");
}

// =============================================================================
// FONCTIONS UTILITAIRES
// =============================================================================

/*
** Vérifie si une chaîne est un nom de canal valide (commence par # ou &).
*/
bool Server::isChannelName(const std::string &s) const
{
	// RFC 1459: channels start with # or & (we support both)
	// RFC 2812 also allows + and ! but those are less common
	return !s.empty() && (s[0] == '#' || s[0] == '&');
}

/*
** Vérifie si un canal existe sur le serveur.
*/
bool Server::channelExists(const std::string &name) const
{
	return _channels.find(name) != _channels.end();
}

/*
** Recherche un client par son nickname.
** Retourne NULL si non trouvé.
*/
Client *Server::getClientByNick(const std::string &nick)
{
	std::map<std::string, int>::iterator it = _nickToFd.find(nick);
	if (it == _nickToFd.end())
		return NULL;
	std::map<int, Client>::iterator c = _clients.find(it->second);
	if (c == _clients.end())
		return NULL;
	return &c->second;
}

/*
** Formate un code numérique IRC sur 3 chiffres (ex: 1 -> "001").
*/
std::string Server::code3(int n) const
{
	std::string s = Utils::itoa(n);
	while (s.size() < 3)
		s = "0" + s;
	return s;
}

// =============================================================================
// ENVOI DE MESSAGES
// =============================================================================

/*
** Envoie une ligne brute à un client (ajoute \r\n automatiquement).
*/
void Server::sendRaw(int fd, const std::string &line)
{
	std::map<int, Client>::iterator it = _clients.find(fd);
	if (it == _clients.end())
		return;
	it->second.outbuf().append(line);
	it->second.outbuf().append("\r\n");
}

/*
** Envoie un message avec le préfixe du serveur.
*/
void Server::sendFromServer(int fd, const std::string &cmdLine)
{
	sendRaw(fd, ":" + _servername + " " + cmdLine);
}

/*
** Envoie une réponse numérique IRC (format: :server CODE target :text).
*/
void Server::sendNumeric(int fd, int code, const std::string &target, const std::string &text)
{
	// :server 001 target :text
	sendRaw(fd, ":" + _servername + " " + code3(code) + " " + target + " " + text);
}

/*
** Envoie un message à tous les membres d'un canal.
** exceptFd: fd à exclure (-1 pour envoyer à tous).
*/
void Server::broadcastToChannel(const std::string &chan, const std::string &line, int exceptFd)
{
	std::map<std::string, Channel>::iterator it = _channels.find(chan);
	if (it == _channels.end())
		return;

	const std::set<int> &mem = it->second.members();
	for (std::set<int>::const_iterator m = mem.begin(); m != mem.end(); ++m)
	{
		if (*m == exceptFd)
			continue;
		sendRaw(*m, line);
	}
}

/*
** Retourne le nickname du client ou "*" si non défini.
** Utilisé pour les réponses numériques avant enregistrement.
*/
std::string Server::safeDisplayName(int fd)
{
	std::map<int, Client>::iterator it = _clients.find(fd);
	if (it == _clients.end())
		return "*";
	return it->second.displayName();
}

// Fonctions d'erreur standard IRC
void Server::errNeedMoreParams(int fd, const std::string &cmd)
{
	sendNumeric(fd, 461, safeDisplayName(fd), cmd + " :Not enough parameters");
}

void Server::errNoSuchNick(int fd, const std::string &nick)
{
	sendNumeric(fd, 401, safeDisplayName(fd), nick + " :No such nick");
}

void Server::errNoSuchChannel(int fd, const std::string &chan)
{
	sendNumeric(fd, 403, safeDisplayName(fd), chan + " :No such channel");
}

void Server::errNotOnChannel(int fd, const std::string &chan)
{
	sendNumeric(fd, 442, safeDisplayName(fd), chan + " :You're not on that channel");
}

void Server::errChanOpNeeded(int fd, const std::string &chan)
{
	sendNumeric(fd, 482, safeDisplayName(fd), chan + " :You're not channel operator");
}

// =============================================================================
// COMMANDES IRC
// =============================================================================

/*
** CAP: Négociation de capacités IRC v3 (support minimal).
** Répond aux sous-commandes LS, REQ, LIST. END ne nécessite pas de réponse.
*/
void Server::cmdCAP(int fd, const Message &msg)
{
	// Minimal CAP handling for modern clients (no capabilities supported)
	if (msg.params().empty())
	{
		sendRaw(fd, ":" + _servername + " CAP * LS :");
		return;
	}

	std::string sub = Utils::toUpper(msg.params()[0]);
	if (sub == "LS")
		sendRaw(fd, ":" + _servername + " CAP * LS :");
	else if (sub == "REQ")
		sendRaw(fd, ":" + _servername + " CAP * ACK :" +
			(msg.params().size() >= 2 ? msg.params()[1] : ""));
	else if (sub == "LIST")
		sendRaw(fd, ":" + _servername + " CAP * LIST :");
	// END: no reply needed
}

/*
** PING: Vérifie que la connexion est active.
** Le serveur répond PONG avec le même token.
*/
void Server::cmdPING(int fd, const Message &msg)
{
	if (msg.params().empty())
	{
		errNeedMoreParams(fd, "PING");
		return;
	}
	// RFC 1459: PONG <server> <token>
	sendRaw(fd, ":" + _servername + " PONG " + _servername + " " + msg.params()[0]);
}

/*
** QUIT: Déconnexion volontaire du client.
** Envoie ERROR au client et QUIT aux autres utilisateurs.
*/
void Server::cmdQUIT(int fd, const Message &msg)
{
	std::string reason = "Quit";
	if (!msg.params().empty())
		reason = msg.params()[0];

	// Send ERROR message to client before disconnecting (RFC 1459)
	sendRaw(fd, "ERROR :Closing Link: " + reason);

	disconnectClient(fd, reason);
}

/*
** PASS: Authentification par mot de passe.
** Doit être envoyé avant NICK et USER. Déconnecte si mot de passe incorrect.
*/
void Server::cmdPASS(int fd, const Message &msg)
{
	Client &c = _clients[fd];
	if (c.isRegistered())
	{
		sendNumeric(fd, 462, c.displayName(), ":You may not reregister");
		return;
	}
	if (msg.params().empty())
	{
		errNeedMoreParams(fd, "PASS");
		return;
	}

	if (msg.params()[0] == _password)
	{
		c.setPassOk(true);
		std::cerr << "[ircserv] Client fd=" << fd << " authenticated successfully" << std::endl;
	}
	else
	{
		std::cerr << "[ircserv] Client fd=" << fd << " failed authentication (bad password)" << std::endl;
		sendNumeric(fd, 464, "*", ":Password incorrect");
		disconnectClient(fd, "Bad password");
	}
}

/*
** NICK: Définit ou change le nickname du client.
** Vérifie la validité du nick et les collisions.
** Si le client a déjà un nick, notifie tous les utilisateurs des canaux communs.
*/
void Server::cmdNICK(int fd, const Message &msg)
{
	Client &c = _clients[fd];

	// PASS must be sent before NICK
	if (!c.hasPass())
	{
		sendNumeric(fd, 464, "*", ":Password required (use PASS first)");
		return;
	}

	if (msg.params().empty())
	{
		sendNumeric(fd, 431, "*", ":No nickname given");
		return;
	}

	std::string newNick = msg.params()[0];

	if (!Utils::isValidNick(newNick))
	{
		sendNumeric(fd, 432, "*", newNick + " :Erroneous nickname");
		return;
	}

	// nick in use
	if (_nickToFd.find(newNick) != _nickToFd.end() && _nickToFd[newNick] != fd)
	{
		sendNumeric(fd, 433, "*", newNick + " :Nickname is already in use");
		return;
	}

	bool wasRegistered = c.isRegistered();
	std::string oldNick = c.nick();

	// update map
	if (!oldNick.empty())
		_nickToFd.erase(oldNick);
	_nickToFd[newNick] = fd;

	// notify nick change if already had nick
	if (!oldNick.empty())
	{
		std::string line = ":" + c.prefix() + " NICK " + newNick;
		// update nickname first? prefix uses nick; so change after line built
		c.setNick(newNick);

		// Collect all unique clients who should see the nick change (RFC 1459)
		// This includes all users sharing a channel with this user, plus the user themselves
		std::set<int> notified;
		notified.insert(fd); // Always notify self

		for (std::set<std::string>::const_iterator it = c.channels().begin(); it != c.channels().end(); ++it)
		{
			std::map<std::string, Channel>::iterator chIt = _channels.find(*it);
			if (chIt == _channels.end())
				continue;
			const std::set<int> &mem = chIt->second.members();
			notified.insert(mem.begin(), mem.end());
		}

		// Send NICK notification once to each unique client
		for (std::set<int>::const_iterator it = notified.begin(); it != notified.end(); ++it)
			sendRaw(*it, line);
	}
	else
	{
		c.setNick(newNick);
	}

	if (!wasRegistered)
		tryRegisterWelcome(fd);
}

/*
** USER: Définit le username et realname du client.
** Format: USER <user> <mode> <unused> :<realname>
** Complète l'enregistrement si PASS et NICK ont été envoyés.
*/
void Server::cmdUSER(int fd, const Message &msg)
{
	Client &c = _clients[fd];

	// PASS must be sent before USER
	if (!c.hasPass())
	{
		sendNumeric(fd, 464, "*", ":Password required (use PASS first)");
		return;
	}

	if (c.isRegistered())
	{
		sendNumeric(fd, 462, c.displayName(), ":You may not reregister");
		return;
	}
	// USER <user> <mode> <unused> :<realname>
	if (msg.params().size() < 4)
	{
		errNeedMoreParams(fd, "USER");
		return;
	}

	std::string user = msg.params()[0];
	std::string real = msg.params()[3];

	c.setUser(user, real);
	tryRegisterWelcome(fd);
}

/*
** JOIN: Rejoint un canal (le crée s'il n'existe pas).
** Format: JOIN #canal [clé]
** Le premier utilisateur devient opérateur.
*/
void Server::cmdJOIN(int fd, const Message &msg)
{
	if (msg.params().empty())
	{
		errNeedMoreParams(fd, "JOIN");
		return;
	}

	std::string chan = msg.params()[0];
	std::string key = (msg.params().size() >= 2) ? msg.params()[1] : "";

	if (!isChannelName(chan))
	{
		errNoSuchChannel(fd, chan);
		return;
	}

	joinChannel(fd, chan, key);
}

/*
** Logique interne pour rejoindre un canal.
** Vérifie les modes +i (invite), +k (clé), +l (limite).
** Envoie JOIN, TOPIC et NAMES au client.
*/
void Server::joinChannel(int fd, const std::string &chan, const std::string &key)
{
	Client &c = _clients[fd];

	if (!channelExists(chan))
	{
		_channels.insert(std::make_pair(chan, Channel(chan)));
		std::cerr << "[ircserv] Channel created: " << chan << " by " << c.nick() << std::endl;
	}

	std::map<std::string, Channel>::iterator chIt = _channels.find(chan);
	Channel &ch = chIt->second;
	if (ch.members().empty())
		ch.addOp(fd);

	if (ch.hasMember(fd))
		return;

	// invite-only
	if (ch.inviteOnly() && !ch.isInvited(c.nick()))
	{
		sendNumeric(fd, 473, c.nick(), chan + " :Cannot join channel (+i)");
		return;
	}

	// key
	if (ch.hasKey() && ch.key() != key)
	{
		sendNumeric(fd, 475, c.nick(), chan + " :Cannot join channel (+k)");
		return;
	}

	// limit
	if (ch.hasLimit() && (int)ch.members().size() >= ch.limit())
	{
		sendNumeric(fd, 471, c.nick(), chan + " :Cannot join channel (+l)");
		return;
	}

	// join
	ch.addMember(fd);
	c.channels().insert(chan);
	if (ch.isInvited(c.nick()))
		ch.uninvite(c.nick());

	// broadcast JOIN
	std::string joinLine = ":" + c.prefix() + " JOIN " + chan;
	broadcastToChannel(chan, joinLine, -1);

	// topic
	if (ch.topic().empty())
		sendNumeric(fd, 331, c.nick(), chan + " :No topic is set");
	else
		sendNumeric(fd, 332, c.nick(), chan + " :" + ch.topic());

	// names list
	sendNamesReply(fd, chan);
	sendNumeric(fd, 366, c.nick(), chan + " :End of /NAMES list");
}

/*
** PRIVMSG: Envoie un message à un utilisateur ou un canal.
** Format: PRIVMSG <cible> :<message>
*/
void Server::cmdPRIVMSG(int fd, const Message &msg)
{
	if (msg.params().size() < 2)
	{
		errNeedMoreParams(fd, "PRIVMSG");
		return;
	}

	Client &c = _clients[fd];
	std::string target = msg.params()[0];
	std::string text = msg.params()[1];

	if (text.empty())
	{
		sendNumeric(fd, 412, c.nick(), ":No text to send");
		return;
	}

	std::string line = ":" + c.prefix() + " PRIVMSG " + target + " :" + text;

	if (isChannelName(target))
	{
		if (!channelExists(target))
		{
			errNoSuchChannel(fd, target);
			return;
		}
		Channel &ch = _channels.find(target)->second;
		if (!ch.hasMember(fd))
		{
			errNotOnChannel(fd, target);
			return;
		}
		broadcastToChannel(target, line, fd);
		return;
	}

	// user target
	Client *dst = getClientByNick(target);
	if (!dst)
	{
		errNoSuchNick(fd, target);
		return;
	}
	sendRaw(dst->fd(), line);
}

/*
** KICK: Expulse un utilisateur d'un canal (opérateur requis).
** Format: KICK #canal utilisateur [:raison]
*/
void Server::cmdKICK(int fd, const Message &msg)
{
	if (msg.params().size() < 2)
	{
		errNeedMoreParams(fd, "KICK");
		return;
	}

	Client &c = _clients[fd];
	std::string chan = msg.params()[0];
	std::string nick = msg.params()[1];
	std::string reason = (msg.params().size() >= 3) ? msg.params()[2] : "Kicked";

	if (!channelExists(chan))
	{
		errNoSuchChannel(fd, chan);
		return;
	}

	Channel &ch = _channels.find(chan)->second;
	if (!ch.hasMember(fd))
	{
		errNotOnChannel(fd, chan);
		return;
	}
	if (!ch.isOp(fd))
	{
		errChanOpNeeded(fd, chan);
		return;
	}

	Client *target = getClientByNick(nick);
	if (!target)
	{
		errNoSuchNick(fd, nick);
		return;
	}
	if (!ch.hasMember(target->fd()))
	{
		sendNumeric(fd, 441, c.nick(), nick + " " + chan + " :They aren't on that channel");
		return;
	}

	std::string line = ":" + c.prefix() + " KICK " + chan + " " + nick + " :" + reason;
	broadcastToChannel(chan, line, -1);

	// remove
	ch.removeMember(target->fd());
	target->channels().erase(chan);

	// delete channel if empty
	if (ch.members().empty())
	{
		std::cerr << "[ircserv] Channel deleted: " << chan << " (empty)" << std::endl;
		_channels.erase(chan);
	}
}

/*
** INVITE: Invite un utilisateur dans un canal.
** Format: INVITE utilisateur #canal
** Opérateur requis seulement si le canal est +i (invite-only).
*/
void Server::cmdINVITE(int fd, const Message &msg)
{
	if (msg.params().size() < 2)
	{
		errNeedMoreParams(fd, "INVITE");
		return;
	}

	Client &c = _clients[fd];
	std::string nick = msg.params()[0];
	std::string chan = msg.params()[1];

	Client *target = getClientByNick(nick);
	if (!target)
	{
		errNoSuchNick(fd, nick);
		return;
	}

	if (!channelExists(chan))
	{
		errNoSuchChannel(fd, chan);
		return;
	}

	Channel &ch = _channels.find(chan)->second;
	if (!ch.hasMember(fd))
	{
		errNotOnChannel(fd, chan);
		return;
	}
	// RFC 1459: op required only if channel is +i (invite-only)
	if (ch.inviteOnly() && !ch.isOp(fd))
	{
		errChanOpNeeded(fd, chan);
		return;
	}

	if (ch.hasMember(target->fd()))
	{
		sendNumeric(fd, 443, c.nick(), nick + " " + chan + " :is already on channel");
		return;
	}

	ch.invite(nick);

	// numeric RPL_INVITING 341
	sendNumeric(fd, 341, c.nick(), nick + " " + chan);

	// send INVITE to target (RFC 1459: INVITE <nick> <channel>)
	sendRaw(target->fd(), ":" + c.prefix() + " INVITE " + nick + " " + chan);
}

/*
** TOPIC: Affiche ou modifie le sujet d'un canal.
** Format: TOPIC #canal [:nouveau_sujet]
** Sans paramètre: affiche le sujet actuel.
** Avec paramètre: modifie le sujet (opérateur requis si +t).
*/
void Server::cmdTOPIC(int fd, const Message &msg)
{
	if (msg.params().empty())
	{
		errNeedMoreParams(fd, "TOPIC");
		return;
	}

	Client &c = _clients[fd];
	std::string chan = msg.params()[0];

	if (!channelExists(chan))
	{
		errNoSuchChannel(fd, chan);
		return;
	}

	Channel &ch = _channels.find(chan)->second;
	if (!ch.hasMember(fd))
	{
		errNotOnChannel(fd, chan);
		return;
	}

	// view
	if (msg.params().size() == 1)
	{
		if (ch.topic().empty())
			sendNumeric(fd, 331, c.nick(), chan + " :No topic is set");
		else
			sendNumeric(fd, 332, c.nick(), chan + " :" + ch.topic());
		return;
	}

	// set
	if (ch.topicOpOnly() && !ch.isOp(fd))
	{
		errChanOpNeeded(fd, chan);
		return;
	}

	std::string topic = msg.params()[1];
	ch.setTopic(topic);

	std::string line = ":" + c.prefix() + " TOPIC " + chan + " :" + topic;
	broadcastToChannel(chan, line, -1);
}

/*
** MODE: Affiche ou modifie les modes d'un canal.
** Format: MODE #canal [+/-modes [paramètres]]
** Modes supportés: i (invite-only), t (topic op-only), k (clé), l (limite), o (op).
*/
void Server::cmdMODE(int fd, const Message &msg)
{
	if (msg.params().empty())
	{
		errNeedMoreParams(fd, "MODE");
		return;
	}

	Client &c = _clients[fd];
	std::string chan = msg.params()[0];

	if (!channelExists(chan))
	{
		errNoSuchChannel(fd, chan);
		return;
	}

	Channel &ch = _channels.find(chan)->second;

	if (msg.params().size() == 1)
	{
		// show modes
		std::string modes = ch.modesString();
		if (modes.empty())
			modes = "+";
		sendNumeric(fd, 324, c.nick(), chan + " " + modes +
			(ch.hasKey() ? " " + ch.key() : "") +
			(ch.hasLimit() ? " " + Utils::itoa(ch.limit()) : ""));
		return;
	}

	if (!ch.hasMember(fd))
	{
		errNotOnChannel(fd, chan);
		return;
	}
	if (!ch.isOp(fd))
	{
		errChanOpNeeded(fd, chan);
		return;
	}

	std::string modeStr = msg.params()[1];
	bool adding = true;
	size_t paramIndex = 2;

	std::string applied = "";
	std::vector<std::string> appliedParams;

	for (size_t i = 0; i < modeStr.size(); i++)
	{
		char m = modeStr[i];
		if (m == '+') { adding = true; continue; }
		if (m == '-') { adding = false; continue; }

		if (m == 'i')
		{
			ch.setInviteOnly(adding);
			applied += (adding ? "+i" : "-i");
		}
		else if (m == 't')
		{
			ch.setTopicOpOnly(adding);
			applied += (adding ? "+t" : "-t");
		}
		else if (m == 'k')
		{
			if (adding)
			{
				if (msg.params().size() <= paramIndex)
				{
					errNeedMoreParams(fd, "MODE");
					return;
				}
				std::string k = msg.params()[paramIndex++];
				ch.setKey(k);
				applied += "+k";
				appliedParams.push_back(k);
			}
			else
			{
				ch.setKey("");
				applied += "-k";
			}
		}
		else if (m == 'l')
		{
			if (adding)
			{
				if (msg.params().size() <= paramIndex)
				{
					errNeedMoreParams(fd, "MODE");
					return;
				}
				int lim = std::atoi(msg.params()[paramIndex++].c_str());
				if (lim <= 0)
					lim = 0;
				ch.setLimit(lim);
				applied += "+l";
				appliedParams.push_back(Utils::itoa(lim));
			}
			else
			{
				ch.setLimit(0);
				applied += "-l";
			}
		}
		else if (m == 'o')
		{
			if (msg.params().size() <= paramIndex)
			{
				errNeedMoreParams(fd, "MODE");
				return;
			}
			std::string nick = msg.params()[paramIndex++];
			Client *target = getClientByNick(nick);
			if (!target)
			{
				errNoSuchNick(fd, nick);
				return;
			}
			if (!ch.hasMember(target->fd()))
			{
				sendNumeric(fd, 441, c.nick(), nick + " " + chan + " :They aren't on that channel");
				return;
			}
			if (adding)
				ch.addOp(target->fd());
			else
				ch.removeOp(target->fd());

			applied += (adding ? "+o" : "-o");
			appliedParams.push_back(nick);
		}
		else
		{
			sendNumeric(fd, 472, c.nick(), std::string(1, m) + " :is unknown mode char to me");
		}
	}

	if (!applied.empty())
	{
		std::string params = "";
		for (size_t i = 0; i < appliedParams.size(); i++)
			params += " " + appliedParams[i];

		std::string line = ":" + c.prefix() + " MODE " + chan + " " + applied + params;
		broadcastToChannel(chan, line, -1);
	}
	// If no valid modes were found in the mode string, show current modes
	else if (modeStr.find_first_of("itklo") == std::string::npos)
	{
		std::string modes = ch.modesString();
		if (modes.empty())
			modes = "+";
		sendNumeric(fd, 324, c.nick(), chan + " " + modes +
			(ch.hasKey() ? " " + ch.key() : "") +
			(ch.hasLimit() ? " " + Utils::itoa(ch.limit()) : ""));
	}
}

/*
** Envoie la liste des membres d'un canal (RPL_NAMREPLY 353).
** Les opérateurs sont préfixés par @.
*/
void Server::sendNamesReply(int fd, const std::string &chan)
{
	std::map<std::string, Channel>::iterator chIt = _channels.find(chan);
	if (chIt == _channels.end())
		return;

	std::map<int, Client>::iterator cIt = _clients.find(fd);
	if (cIt == _clients.end())
		return;

	Client &c = cIt->second;
	Channel &ch = chIt->second;

	std::string names = "";
	const std::set<int> &mem = ch.members();
	for (std::set<int>::const_iterator it = mem.begin(); it != mem.end(); ++it)
	{
		std::map<int, Client>::iterator mcIt = _clients.find(*it);
		if (mcIt == _clients.end())
			continue;
		Client &mc = mcIt->second;
		if (!names.empty())
			names += " ";
		if (ch.isOp(*it))
			names += "@";
		names += mc.nick();
	}
	sendNumeric(fd, 353, c.nick(), "= " + chan + " :" + names);
}

/*
** PART: Quitte un canal.
** Format: PART #canal [:raison]
*/
void Server::cmdPART(int fd, const Message &msg)
{
	if (msg.params().empty())
	{
		errNeedMoreParams(fd, "PART");
		return;
	}

	std::string chan = msg.params()[0];
	std::string reason = (msg.params().size() >= 2) ? msg.params()[1] : "";

	partChannel(fd, chan, reason);
}

/*
** Logique interne pour quitter un canal.
** Notifie les membres et supprime le canal s'il devient vide.
*/
void Server::partChannel(int fd, const std::string &chan, const std::string &reason)
{
	Client &c = _clients[fd];

	if (!channelExists(chan))
	{
		errNoSuchChannel(fd, chan);
		return;
	}

	Channel &ch = _channels.find(chan)->second;
	if (!ch.hasMember(fd))
	{
		errNotOnChannel(fd, chan);
		return;
	}

	// Build PART message
	std::string line = ":" + c.prefix() + " PART " + chan;
	if (!reason.empty())
		line += " :" + reason;

	// Broadcast PART to channel (including sender)
	broadcastToChannel(chan, line, -1);

	// Remove from channel
	ch.removeMember(fd);
	c.channels().erase(chan);

	// Delete channel if empty
	if (ch.members().empty())
	{
		std::cerr << "[ircserv] Channel deleted: " << chan << " (empty)" << std::endl;
		_channels.erase(chan);
	}
}

/*
** NAMES: Liste les membres d'un ou tous les canaux.
** Format: NAMES [#canal]
** Sans paramètre: liste tous les canaux visibles.
*/
void Server::cmdNAMES(int fd, const Message &msg)
{
	std::map<int, Client>::iterator cIt = _clients.find(fd);
	if (cIt == _clients.end())
		return;
	Client &c = cIt->second;

	if (msg.params().empty())
	{
		// List all visible channels
		for (std::map<std::string, Channel>::iterator it = _channels.begin();
			 it != _channels.end(); ++it)
		{
			sendNamesReply(fd, it->first);
		}
		sendNumeric(fd, 366, c.nick(), "* :End of /NAMES list");
		return;
	}

	std::string chan = msg.params()[0];
	if (!channelExists(chan))
	{
		sendNumeric(fd, 366, c.nick(), chan + " :End of /NAMES list");
		return;
	}

	sendNamesReply(fd, chan);
	sendNumeric(fd, 366, c.nick(), chan + " :End of /NAMES list");
}

/*
** Retire un client de tous ses canaux lors d'une déconnexion.
** Envoie QUIT une seule fois à chaque utilisateur concerné (dédupliqué).
*/
void Server::partAllChannels(int fd, const std::string &reason)
{
	std::map<int, Client>::iterator it = _clients.find(fd);
	if (it == _clients.end())
		return;

	Client &c = it->second;

	// copy channel names to avoid iterator invalidation
	std::vector<std::string> chans;
	for (std::set<std::string>::const_iterator ci = c.channels().begin(); ci != c.channels().end(); ++ci)
		chans.push_back(*ci);

	// Collect all unique clients who should receive QUIT (RFC 1459)
	std::set<int> notified;
	for (size_t i = 0; i < chans.size(); i++)
	{
		std::map<std::string, Channel>::iterator chIt = _channels.find(chans[i]);
		if (chIt == _channels.end())
			continue;
		const std::set<int> &mem = chIt->second.members();
		notified.insert(mem.begin(), mem.end());
	}
	notified.erase(fd); // Don't send to self

	// Send QUIT once to each unique client
	std::string line = ":" + c.prefix() + " QUIT :" + reason;
	for (std::set<int>::const_iterator ni = notified.begin(); ni != notified.end(); ++ni)
		sendRaw(*ni, line);

	// Remove from all channels
	for (size_t i = 0; i < chans.size(); i++)
	{
		std::map<std::string, Channel>::iterator chIt = _channels.find(chans[i]);
		if (chIt == _channels.end())
			continue;

		Channel &ch = chIt->second;
		ch.removeMember(fd);

		// delete if empty
		if (ch.members().empty())
		{
			std::cerr << "[ircserv] Channel deleted: " << chans[i] << " (empty)" << std::endl;
			_channels.erase(chans[i]);
		}
	}

	c.channels().clear();
}
