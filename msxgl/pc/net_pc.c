// MSX Adventure - robos no PC: a rede de verdade, no lugar do network/net_unapi.c do MSXgl
//
// Um MSX usa sempre a porta do jogo. Aqui varios jogadores dividem um endereco, entao cada um tem
// a sua porta, logo acima; o net_party responde para a porta de onde veio o pacote. A porta do
// jogo so serve para ouvir os pedidos feitos a todos.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/socket.h>
#include <unistd.h>
#include "data.h"
#include "network/net_driver.h"

u8 g_UnapiIP[4];
u16 g_PcPort, g_PcMyPort;
static int s_Mine = -1, s_All = -1;

static struct sockaddr_in To(u32 ip, u16 port)
{
	struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = ip };
	return a;
}

static int Open(u16 port, int shared)
{
	int s = socket(AF_INET, SOCK_DGRAM, 0), on = 1;
	struct sockaddr_in a = To(INADDR_ANY, port);
	setsockopt(s, SOL_SOCKET, SO_BROADCAST, &on, sizeof(on));
	if (shared)
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
	if (bind(s, (struct sockaddr*)&a, sizeof(a)))
	{
		close(s);
		return -1;
	}
	fcntl(s, F_SETFL, O_NONBLOCK);
	return s;
}

bool Unapi_Detect()
{
	// O endereco deste PC na rede: o da rota de saida. Nenhum pacote e mandado
	int s = socket(AF_INET, SOCK_DGRAM, 0);
	struct sockaddr_in a = To(inet_addr(g_Pc.msxs ? g_Pc.msx[0] : "192.0.2.1"), 9);
	socklen_t n = sizeof(a);
	if (!connect(s, (struct sockaddr*)&a, sizeof(a)) && !getsockname(s, (struct sockaddr*)&a, &n))
		memcpy(g_UnapiIP, &a.sin_addr, 4);
	close(s);
	return TRUE;
}

u8 Unapi_GetStatus() { return NET_STATUS_ONLINE; }

void Unapi_UDP_Close()
{
	if (s_Mine >= 0)
		close(s_Mine);
	if (s_All >= 0)
		close(s_All);
	s_Mine = s_All = -1;
}

void Unapi_Shutdown() { Unapi_UDP_Close(); }

bool Unapi_UDP_Open(u16 port)
{
	Unapi_UDP_Close();
	g_PcPort = port;
	for (int i = 1; i < PC_PORTS && s_Mine < 0; ++i)
		s_Mine = Open(g_PcMyPort = port + i, 0);
	s_All = Open(port, 1);
	return s_Mine >= 0;
}

bool Unapi_UDP_IsReady() { return s_Mine >= 0; }
void Unapi_UDP_Send(const u8* data, u8 size) { (void)data; (void)size; }
u8 Unapi_UDP_Receive() { return 0; }
bool Unapi_Port_Open(u16 port) { return Unapi_UDP_Open(port); }

u8 Unapi_Port_Receive(Net_Address* from)
{
	const int sockets[2] = { s_Mine, s_All };
	for (int i = 0; i < 2; ++i)
	{
		if (sockets[i] < 0)
			continue;
		for (int tries = 0; tries < 64; ++tries)
		{
			struct sockaddr_in a;
			socklen_t len = sizeof(a);
			u8 data[2048];
			ssize_t n = recvfrom(sockets[i], data, sizeof(data), 0, (struct sockaddr*)&a, &len);
			if (n < 0 && errno == ECONNREFUSED)
				continue;						// ninguem numa porta deste PC
			if (n < 0)
				break;
			// O que este PC manda a todos ja veio pelo 127.0.0.1
			if (n == 0 || n > NET_PACKET_MAX || (i == 1 && !memcmp(&a.sin_addr, g_UnapiIP, 4)))
				continue;
			memcpy(g_NetBuffer, data, n);
			g_NetBuffer[n] = 0;
			memcpy(from->IP, &a.sin_addr, 4);
			from->Port = ntohs(a.sin_port);
			return (u8)n;
		}
	}
	return 0;
}

static void Send(u32 ip, u16 port, const u8* data, u8 size)
{
	struct sockaddr_in a = To(ip, port);
	if (sendto(s_Mine, data, size, 0, (struct sockaddr*)&a, sizeof(a)) < 0 && errno == ECONNREFUSED)
		sendto(s_Mine, data, size, 0, (struct sockaddr*)&a, sizeof(a));		// o erro era de um pacote anterior
}

bool Unapi_Port_Send(const Net_Address* to, const u8* data, u8 size)
{
	u32 ip;
	memcpy(&ip, to->IP, 4);
	if (s_Mine < 0)
		return FALSE;
	Send(ip, to->Port, data, size);
	if (ip == INADDR_BROADCAST)
	{
		for (int i = 0; i < g_Pc.msxs; ++i)
			Send(inet_addr(g_Pc.msx[i]), g_PcPort, data, size);
		for (int i = 1; i < PC_PORTS; ++i)
			if (g_PcPort + i != g_PcMyPort)
				Send(htonl(INADDR_LOOPBACK), g_PcPort + i, data, size);
	}
	return TRUE;
}
