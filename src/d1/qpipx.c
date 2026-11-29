/*
THE COMPUTER CODE CONTAINED HEREIN IS THE SOLE PROPERTY OF PARALLAX
SOFTWARE CORPORATION ("PARALLAX").  PARALLAX, IN DISTRIBUTING THE CODE TO
END-USERS, AND SUBJECT TO ALL OF THE TERMS AND CONDITIONS HEREIN, GRANTS A
ROYALTY-FREE, PERPETUAL LICENSE TO SUCH END-USERS FOR USE BY SUCH END-USERS
IN USING, DISPLAYING,  AND CREATING DERIVATIVE WORKS THEREOF, SO LONG AS
SUCH USE, DISPLAY OR CREATION IS FOR NON-COMMERCIAL, ROYALTY OR REVENUE
FREE PURPOSES.  IN NO EVENT SHALL THE END-USER USE THE COMPUTER CODE
CONTAINED HEREIN FOR REVENUE-BEARING PURPOSES.  THE END-USER UNDERSTANDS
AND AGREES TO THE TERMS HEREIN AND ACCEPTS THE SAME BY USE OF THIS FILE.
COPYRIGHT 1993-1998 PARALLAX SOFTWARE CORPORATION.  ALL RIGHTS RESERVED.
QuadPyro: derived from Parallax's Descent 1.5 source; see LICENSE.
*/
/* qpipx.c: Parallax's IPX layer (BIOS/IPX.C) on Win95's own IPX (NWLink, "IPX/SPX-compatible Protocol")
   through Winsock 1.1, so QuadPyro plays network games with DOS Descent 1.5.

   Kept from IPX.C, byte for byte on the wire: socket 0x5100 (+ -socket N), packet type 4, payload =
   a 4-byte packet number then the game's data (at most IPX_MAX_DATA_SIZE), broadcasts to every network
   in the list (ours first; descent.net adds more) and straight to every user in descent.usr, packets
   from our own node dropped, and ipx_get_packet_data handing back the lowest packet number first from
   a 64-packet store. ipx_init's return codes are Parallax's (3: no IPX, -2: socket in use).

   Replaced: the real-mode IPX calls (int 7Ah) and the listen ECBs. A non-blocking datagram socket is
   drained on each ipx_get_packet_data; NWLink routes, so ipx_get_local_target just copies the node. */
#define WIN32_LEAN_AND_MEAN
#pragma pack(push, 8)	/* the game is built /Zp1; Winsock's structs (WSADATA) must keep their own layout */
#include <windows.h>
#include <winsock.h>
#include <wsipx.h>
#include <wsnwlink.h>
#pragma pack(pop)
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef unsigned char ubyte;
typedef unsigned int uint;

#define IPX_MAX_DATA_SIZE (542)	/* BIOS/IPX.H */

typedef struct packet_data { int packetnum; ubyte data[IPX_MAX_DATA_SIZE]; } packet_data;
typedef struct user_address { ubyte network[4]; ubyte node[6]; ubyte address[6]; } user_address;

#define MAX_USERS 64
int Ipx_num_users = 0;
user_address Ipx_users[MAX_USERS];
#define MAX_NETWORKS 64
int Ipx_num_networks = 0;
uint Ipx_networks[MAX_NETWORKS];
int ipx_packetnum = 0;

#define MAX_PACKETS 64
static packet_data packet_buffers[MAX_PACKETS];
static short packet_free_list[MAX_PACKETS];
static int num_packets = 0;
static int largest_packet_index = 0;
static short packet_size[MAX_PACKETS];

static SOCKET sock = INVALID_SOCKET;
static int wsa_up;
static unsigned short ipx_socket_no;	/* host order */
unsigned long ipx_network = 0;	/* wire order, as IPX.C kept it */
static ubyte ipx_my_node[6];
ubyte ipx_installed = 0;
static int neterrors;

static void free_packet(int id)
{
	packet_buffers[id].packetnum = -1;
	packet_free_list[--num_packets] = id;
	if (largest_packet_index == id)
		while ((--largest_packet_index > 0) && (packet_buffers[largest_packet_index].packetnum == -1));
}
static void reset_buffers(void)
{
	int i;
	for (i = 0; i < MAX_PACKETS; i++) { packet_buffers[i].packetnum = -1; packet_free_list[i] = (short)i; }
	num_packets = 0;
	largest_packet_index = 0;
}

/* got_new_packet: one datagram (packet number + data) from node src */
static void got_new_packet(const ubyte *buf, int len, const ubyte *src)
{
	int id, datasize;
	if (!memcmp(src, ipx_my_node, 6)) return;	/* our own broadcast */
	datasize = len;	/* IPX.C: ipx.length - sizeof(ipx_header): the packet number and the data */
	if (datasize > 0 && datasize <= (int)sizeof(packet_data)) {
		if (num_packets >= MAX_PACKETS) { neterrors++; return; }
		id = packet_free_list[num_packets++];
		if (id > largest_packet_index) largest_packet_index = id;
		packet_size[id] = (short)(datasize - sizeof(int));
		memcpy(&packet_buffers[id].packetnum, buf, sizeof(int));
		if (packet_buffers[id].packetnum < 0 || packet_size[id] < 0) { packet_buffers[id].packetnum = -1; free_packet(id); neterrors++; return; }
		memcpy(packet_buffers[id].data, buf + sizeof(int), packet_size[id]);
	} else neterrors++;
}

int ipx_get_packet_data(ubyte *data)
{
	int i, best, best_id, size;
	if (!ipx_installed) return 0;
	for (;;) {	/* the listen ECBs: whatever has arrived */
		static ubyte buf[sizeof(packet_data) + 64];
		SOCKADDR_IPX from;
		int fl = sizeof(from), n = recvfrom(sock, (char *)buf, sizeof(buf), 0, (struct sockaddr *)&from, &fl);
		if (n == SOCKET_ERROR) {
			int e = WSAGetLastError();
			if (e != WSAEWOULDBLOCK && e != WSAEMSGSIZE) neterrors++;
			if (e == WSAEMSGSIZE) continue;
			break;
		}
		got_new_packet(buf, n, (const ubyte *)from.sa_nodenum);
	}
	best = -1;
	best_id = -1;
	for (i = 0; i <= largest_packet_index; i++)
		if (packet_buffers[i].packetnum > -1)
			if (best == -1 || (packet_buffers[i].packetnum < best)) { best = packet_buffers[i].packetnum; best_id = i; }
	if (best_id < 0) return 0;
	size = packet_size[best_id];
	memcpy(data, packet_buffers[best_id].data, size);
	free_packet(best_id);
	return size;
}

ubyte *ipx_get_my_local_address(void) { return ipx_my_node; }
ubyte *ipx_get_my_server_address(void) { return (ubyte *)&ipx_network; }

void ipx_get_local_target(ubyte *server, ubyte *node, ubyte *local_target)
{
	(void)server;
	memcpy(local_target, node, 6);	/* NWLink routes: the "immediate address" is not ours to pick */
}

static void ipx_close(void)
{
	if (sock != INVALID_SOCKET) { closesocket(sock); sock = INVALID_SOCKET; }
	ipx_installed = 0;
	if (wsa_up) { WSACleanup(); wsa_up = 0; }
}

static int open_socket(unsigned short socket_number, SOCKET *out)
{
	SOCKADDR_IPX a;
	SOCKET s = socket(AF_IPX, SOCK_DGRAM, NSPROTO_IPX);
	BOOL on = TRUE;
	u_long nb = 1;
	int ptype = 4;	/* IPX.C: packet_type 4 */
	if (s == INVALID_SOCKET) return 3;
	setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof(on));
	setsockopt(s, NSPROTO_IPX, IPX_PTYPE, (const char *)&ptype, sizeof(ptype));
	memset(&a, 0, sizeof(a));
	a.sa_family = AF_IPX;
	a.sa_socket = htons(socket_number);
	if (bind(s, (struct sockaddr *)&a, sizeof(a)) == SOCKET_ERROR) { closesocket(s); return -2; }
	ioctlsocket(s, FIONBIO, &nb);
	*out = s;
	return 0;
}

int ipx_init(int socket_number, int show_address)
{
	WSADATA w;
	SOCKADDR_IPX me;
	int r, ml = sizeof(me);
	ipx_packetnum = 0;
	reset_buffers();
	if (!wsa_up) {
		if (WSAStartup(MAKEWORD(1, 1), &w)) { fprintf(stderr, "qpipx: no Winsock: network off\n"); return 3; }
		wsa_up = 1;
		atexit(ipx_close);
	}
	r = open_socket((unsigned short)socket_number, &sock);
	if (r == 3) {
		fprintf(stderr, "qpipx: no IPX (Winsock error %d): network off. Install Win95's \"IPX/SPX-compatible Protocol\" (Control Panel, Network).\n", WSAGetLastError());
		return 3;
	}
	if (r) { fprintf(stderr, "qpipx: IPX socket 0x%x in use: network off (another game running? try -socket N)\n", socket_number); return r; }
	ipx_socket_no = (unsigned short)socket_number;
	if (getsockname(sock, (struct sockaddr *)&me, &ml) == SOCKET_ERROR) {
		fprintf(stderr, "qpipx: no IPX address (Winsock error %d): network off\n", WSAGetLastError());
		closesocket(sock); sock = INVALID_SOCKET;
		return -2;
	}
	ipx_installed = 1;
	memcpy(&ipx_network, me.sa_netnum, 4);
	memcpy(ipx_my_node, me.sa_nodenum, 6);
	Ipx_num_networks = 0;
	memcpy(&Ipx_networks[Ipx_num_networks++], &ipx_network, 4);
	{
		const ubyte *n = (const ubyte *)me.sa_netnum, *d = ipx_my_node;
		fprintf(stderr, "qpipx: IPX socket 0x%x, address %02X%02X%02X%02X/%02X%02X%02X%02X%02X%02X\n", socket_number,
			n[0], n[1], n[2], n[3], d[0], d[1], d[2], d[3], d[4], d[5]);
	}
	(void)show_address;	/* the address is always in d1err.log */
	return 0;
}

void ipx_send_packet_data(ubyte *data, int datasize, ubyte *network, ubyte *address, ubyte *immediate_address)
{
	static ubyte buf[sizeof(int) + IPX_MAX_DATA_SIZE];
	SOCKADDR_IPX to;
	(void)immediate_address;
	if (!ipx_installed) return;
	if (datasize >= IPX_MAX_DATA_SIZE) { fprintf(stderr, "qpipx: data too big (%d)\n", datasize); return; }
	memset(&to, 0, sizeof(to));
	to.sa_family = AF_IPX;
	memcpy(to.sa_netnum, network, 4);	/* IPX.C put 0 for our own network; NWLink wants it as it is */
	memcpy(to.sa_nodenum, address, 6);
	to.sa_socket = htons(ipx_socket_no);
	memcpy(buf, &ipx_packetnum, sizeof(int));
	ipx_packetnum++;
	memcpy(buf + sizeof(int), data, datasize);
	if (sendto(sock, (const char *)buf, (int)sizeof(int) + datasize, 0, (struct sockaddr *)&to, sizeof(to)) == SOCKET_ERROR) neterrors++;
}

void ipx_send_broadcast_packet_data(ubyte *data, int datasize)
{
	int i, j;
	ubyte broadcast[] = { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
	ubyte local_address[6];
	for (i = 0; i < Ipx_num_networks; i++) {	/* all networks in the list, ours included */
		if (memcmp(&Ipx_networks[i], &ipx_network, 4)) {
			ipx_get_local_target((ubyte *)&Ipx_networks[i], broadcast, local_address);
			ipx_send_packet_data(data, datasize, (ubyte *)&Ipx_networks[i], broadcast, local_address);
		} else ipx_send_packet_data(data, datasize, (ubyte *)&Ipx_networks[i], broadcast, broadcast);
	}
	for (i = 0; i < Ipx_num_users; i++) {	/* directly to users not on a listed network */
		if (memcmp(Ipx_users[i].network, &ipx_network, 4)) {
			for (j = 0; j < Ipx_num_networks; j++)
				if (!memcmp(Ipx_users[i].network, &Ipx_networks[j], 4)) break;
			if (j < Ipx_num_networks) continue;
			ipx_send_packet_data(data, datasize, Ipx_users[i].network, Ipx_users[i].node, Ipx_users[i].address);
		}
	}
}

void ipx_send_internetwork_packet_data(ubyte *data, int datasize, ubyte *server, ubyte *address)
{
	ubyte local_address[6];
	if ((*(uint *)server) != 0) {
		ipx_get_local_target(server, address, local_address);
		ipx_send_packet_data(data, datasize, server, address, local_address);
	} else ipx_send_packet_data(data, datasize, (ubyte *)&ipx_network, address, address);	/* "old method, no server info": our network */
}

int ipx_change_default_socket(unsigned short socket_number)
{
	SOCKET s;
	int r;
	if (!ipx_installed) return -3;
	if ((r = open_socket(socket_number, &s)) != 0) return -2;
	closesocket(sock);
	sock = s;
	ipx_socket_no = socket_number;
	ipx_packetnum = 0;
	reset_buffers();
	fprintf(stderr, "qpipx: now on IPX socket 0x%x\n", socket_number);
	return 0;
}

/* descent.usr: NNNNNNNN/NNNNNNNNNNNN lines (network/node), ';' comments */
void ipx_read_user_file(char *filename)
{
	FILE *fp;
	user_address tmp;
	char temp_line[132], *p1;
	if (!filename) return;
	Ipx_num_users = 0;
	if ((fp = fopen(filename, "rt")) == NULL) return;
	while (fgets(temp_line, 132, fp)) {
		unsigned v[10];
		int k;
		p1 = strchr(temp_line, '\n'); if (p1) *p1 = '\0';
		p1 = strchr(temp_line, ';'); if (p1) *p1 = '\0';
		if (sscanf(temp_line, "%2x%2x%2x%2x/%2x%2x%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8], &v[9]) != 10) continue;
		for (k = 0; k < 4; k++) tmp.network[k] = (ubyte)v[k];
		for (k = 0; k < 6; k++) tmp.node[k] = (ubyte)v[4 + k];
		if (Ipx_num_users >= MAX_USERS) { fprintf(stderr, "qpipx: too many addresses in %s (limit %d)\n", filename, MAX_USERS); break; }
		ipx_get_local_target(tmp.network, tmp.node, tmp.address);
		Ipx_users[Ipx_num_users++] = tmp;
		fprintf(stderr, "qpipx: broadcast user %s\n", temp_line);
	}
	fclose(fp);
}

/* descent.net: NNNNNNNN lines (more networks to broadcast to) */
void ipx_read_network_file(char *filename)
{
	FILE *fp;
	char temp_line[132], *p1;
	if (!filename) return;
	if ((fp = fopen(filename, "rt")) == NULL) return;
	while (fgets(temp_line, 132, fp)) {
		unsigned v[4];
		ubyte net[4];
		int j, k;
		p1 = strchr(temp_line, '\n'); if (p1) *p1 = '\0';
		p1 = strchr(temp_line, ';'); if (p1) *p1 = '\0';
		if (sscanf(temp_line, "%2x%2x%2x%2x", &v[0], &v[1], &v[2], &v[3]) != 4) continue;
		for (k = 0; k < 4; k++) net[k] = (ubyte)v[k];
		if (Ipx_num_networks >= MAX_NETWORKS) { fprintf(stderr, "qpipx: too many networks in %s (limit %d)\n", filename, MAX_NETWORKS); break; }
		for (j = 0; j < Ipx_num_networks; j++) if (!memcmp(&Ipx_networks[j], net, 4)) break;
		if (j >= Ipx_num_networks) { memcpy(&Ipx_networks[Ipx_num_networks++], net, 4); fprintf(stderr, "qpipx: network %s\n", temp_line); }
	}
	fclose(fp);
}
