#include "Server.hpp"
#include <iostream>
#include <cstdlib>

static bool isPortValid(const std::string &p)
{
	if (p.empty())
		return false;
	for (size_t i = 0; i < p.size(); i++)
		if (p[i] < '0' || p[i] > '9')
			return false;
	long v = std::atol(p.c_str());
	return (v > 0 && v <= 65535);
}

int main(int ac, char **av)
{
	if (ac != 3)
	{
		std::cerr << "Usage: ./ircserv <port> <password>\n";
		return 1;
	}

	std::string port = av[1];
	std::string pass = av[2];

	if (!isPortValid(port))
	{
		std::cerr << "Error: invalid port\n";
		return 1;
	}
	if (pass.empty())
	{
		std::cerr << "Error: password cannot be empty\n";
		return 1;
	}
	
	try
	{
		Server s(port, pass);
		s.run();
	}
	catch (const std::exception &e)
	{
		std::cerr << "Fatal: " << e.what() << "\n";
		return 1;
	}
	return 0;
}
