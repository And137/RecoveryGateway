# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 And137. Part of a modified RecoveryGateway (Mattboxx Edition).
"""Actual multicast-relay core of main/mesh_relay.c.

Covered: default settings (off, 224.0.0.69:4403 and 239.0.0.69:4403, tunnel port 4430, the Tailnet
allowed on TCP 4403), settings validation (mode, bridge flag, reserved bytes, tunnel port, peer and group
addresses, duplicates, port clashes, enabled without peers or groups, TCP flags), peer field and list parsing
(limits, malformed addresses, leading zeros, missing ports, separators,
trailing commas) and formatting round trips, the tunnel frame (encode/decode,
size limits, wrong magic/version, port 0), the duplicate window (repeat,
expiry, slot reuse, timer wrap) and peer and port-family lookup; groups sharing a port, the 224.0.0.69 exception;
the TCP 4403 filter's decision (listed peer, its advertised subnets by longest prefix, another device's own
address, everything else). Sockets, IGMP membership, packet parsing, microlink and the HTTP API are NOT covered.
MESH_RELAY_SANITIZE=1 adds ASan/UBSan on Linux.
"""
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'main/mesh_relay.c').read_text(encoding='utf-8')
core = source.split('/* --- mesh relay core (begin) --- */', 1)[1].split('/* --- mesh relay core (end) --- */', 1)[0]

PROGRAM = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "mesh_relay.h"
''' + core + r'''
#define IP(a,b,c,d) ((uint32_t)(a)|(uint32_t)(b)<<8|(uint32_t)(c)<<16|(uint32_t)(d)<<24)
static bool valid(const mesh_relay_config_t *c){char why[96]="";bool v=mesh_relay_config_valid(c,why,sizeof why);assert(v||why[0]);return v;}
static bool peers(const char *t,uint32_t out[MESH_RELAY_MAX_PEERS]){char why[96]="";bool v=mesh_relay_parse_peers(t,out,why,sizeof why);assert(v||why[0]);return v;}
static bool groups(const char *t,mesh_relay_group_t out[4]){char why[96]="";bool v=mesh_relay_parse_groups(t,out,why,sizeof why);assert(v||why[0]);return v;}
static bool peer(const char *t,uint32_t *out){char why[96]="";bool v=mesh_relay_parse_peer(t,out,why,sizeof why);assert(v||why[0]);return v;}
static mesh_relay_config_t on(void){mesh_relay_config_t c;mesh_relay_default_config(&c);c.enabled=1;c.peers[0]=IP(100,64,0,2);return c;}

int main(void){
    /* Defaults: off, Meshtastic's group, valid. */
    mesh_relay_config_t c;mesh_relay_default_config(&c);
    assert(!c.enabled&&c.iface==MESH_RELAY_IF_UPLINK&&c.tunnel_port==4430&&c.bridge==1&&c.tailnet_tcp==1);
    for(int i=0;i<MESH_RELAY_MAX_PEERS;i++)assert(!c.peers[i]&&!c.peer_tcp[i]);
    assert(sizeof(mesh_relay_config_t)==92&&MESH_RELAY_MAX_PEERS==10&&MESH_RELAY_SEEN_SLOTS==64);
    assert(c.groups[0].group==IP(224,0,0,69)&&c.groups[0].port==4403&&c.groups[1].group==IP(239,0,0,69)&&c.groups[1].port==4403&&!c.groups[2].port);
    assert(valid(&c)&&!mesh_relay_config_valid(NULL,NULL,0));
    /* Enabled needs a peer and a group. */
    assert(!valid(&c)||!c.enabled);
    c.enabled=1;assert(!valid(&c));
    c=on();assert(valid(&c));
    c=on();memset(c.groups,0,sizeof c.groups);assert(!valid(&c));
    /* Mode and ports. */
    c=on();c.enabled=2;assert(!valid(&c));
    c=on();c.iface=2;assert(!valid(&c));
    c=on();c.iface=MESH_RELAY_IF_AP;assert(valid(&c));
    c=on();c.bridge=0;assert(valid(&c));c.bridge=2;assert(!valid(&c));
    c=on();c.reserved[0]=1;assert(!valid(&c));
    c=on();c.tailnet_tcp=0;assert(valid(&c));c.tailnet_tcp=2;assert(!valid(&c));
    c=on();c.peer_tcp[0]=1;assert(valid(&c));c.peer_tcp[0]=2;assert(!valid(&c));
    c=on();c.peer_tcp[1]=1;assert(!valid(&c));                                  /* TCP flag on an empty field */
    c=on();c.peers[4]=IP(100,64,0,9);c.peer_tcp[4]=1;assert(valid(&c));          /* gaps between fields are fine */
    c=on();c.peers[9]=IP(100,64,0,19);c.peer_tcp[9]=1;assert(valid(&c));        /* the tenth field */
    c=on();c.peers[9]=IP(100,64,0,2);assert(!valid(&c));                          /* listed twice, far apart */
    c=on();c.reserved[3]=1;assert(!valid(&c));
    c=on();c.tunnel_port=0;assert(!valid(&c));
    c=on();c.tunnel_port=4403;assert(!valid(&c));
    c=on();c.groups[2].group=IP(239,0,0,70);c.groups[2].port=4403;assert(valid(&c));   /* a third group on the same port */
    c=on();c.groups[2].group=IP(239,0,0,69);c.groups[2].port=4403;assert(!valid(&c));  /* the same group twice */
    c=on();c.groups[2].group=IP(239,0,0,69);c.groups[2].port=4404;assert(valid(&c));   /* same group, another port */
    c=on();c.groups[2].group=IP(239,0,0,70);assert(!valid(&c));              /* group without a port */
    /* Peer and group addresses. */
    uint32_t bad_peers[]={IP(239,0,0,1),IP(255,255,255,255),IP(127,0,0,1),IP(0,1,2,3),IP(224,0,0,1)};
    for(unsigned i=0;i<sizeof bad_peers/sizeof *bad_peers;i++){c=on();c.peers[1]=bad_peers[i];assert(!valid(&c));}
    c=on();c.peers[2]=IP(100,64,0,2);assert(!valid(&c));
    c=on();c.peers[3]=IP(192,168,1,109);assert(valid(&c));
    uint32_t bad_groups[]={IP(224,0,0,251),IP(224,0,0,1),IP(224,0,0,68),IP(224,0,0,70),IP(192,168,1,1),IP(240,0,0,1)};
    for(unsigned i=0;i<sizeof bad_groups/sizeof *bad_groups;i++){c=on();c.groups[0].group=bad_groups[i];assert(!valid(&c));}
    c=on();c.groups[0].group=IP(224,0,1,1);assert(valid(&c));
    c=on();memset(c.groups,0,sizeof c.groups);c.groups[0].group=IP(224,0,0,69);c.groups[0].port=4403;assert(valid(&c));

    /* Peer lists. */
    uint32_t p[MESH_RELAY_MAX_PEERS]={1,2,3,4,5};
    assert(peers("",p)&&!p[0]&&!p[1]&&!p[2]&&!p[3]&&!p[4]);
    assert(peers("  100.64.0.2 ",p)&&p[0]==IP(100,64,0,2)&&!p[1]);
    assert(peers("100.64.0.2,192.168.1.109 , 10.0.0.1,100.100.1.1",p)&&p[1]==IP(192,168,1,109)&&p[3]==IP(100,100,1,1)&&!p[4]);
    assert(peers("1.1.1.1,2.2.2.2,3.3.3.3,4.4.4.4,5.5.5.5",p)&&p[4]==IP(5,5,5,5)&&!p[5]);
    assert(peers("1.1.1.1,2.2.2.2,3.3.3.3,4.4.4.4,5.5.5.5,6.6.6.6,7.7.7.7,8.8.8.8,9.9.9.9,10.10.10.10",p)&&p[9]==IP(10,10,10,10));
    {char why[96]="";uint32_t keep[MESH_RELAY_MAX_PEERS];
     assert(!mesh_relay_parse_peers("1.1.1.1,2.2.2.2,3.3.3.3,4.4.4.4,5.5.5.5,6.6.6.6,7.7.7.7,8.8.8.8,9.9.9.9,10.10.10.10,11.11.11.11",keep,why,sizeof why));
     assert(!strcmp(why,"at most 10 peers"));}
    const char *bad_peer_text[]={"100.64.0","100.64.0.256","100.64.0.02","100.64.0.2,","100.64.0.2 100.64.0.3","100.64.0.2,,1.2.3.4",
        "239.0.0.69","a.b.c.d","1.2.3.4,1.2.3.4","1.1.1.1,2.2.2.2,3.3.3.3,4.4.4.4,5.5.5.5,6.6.6.6,7.7.7.7,8.8.8.8,9.9.9.9,1.2.3.4,1.1.1.1","1.2.3.4x","1234.1.1.1"};
    for(unsigned i=0;i<sizeof bad_peer_text/sizeof *bad_peer_text;i++){uint32_t keep[MESH_RELAY_MAX_PEERS]={9,9,9,9,9};assert(!peers(bad_peer_text[i],keep));assert(keep[0]==9);}
    /* One peer field. */
    uint32_t one=7;
    assert(peer("",&one)&&!one);one=7;assert(peer("   ",&one)&&!one);assert(peer(NULL,&one)&&!one);
    assert(peer(" 100.64.0.2 ",&one)&&one==IP(100,64,0,2));
    const char *bad_peer_field[]={"100.64.0.2,","100.64.0.2 100.64.0.3","239.0.0.1","127.0.0.1","100.64.0","x"};
    for(unsigned i=0;i<sizeof bad_peer_field/sizeof *bad_peer_field;i++){one=7;assert(!peer(bad_peer_field[i],&one)&&one==7);}
    /* Group lists. */
    mesh_relay_group_t g[4];
    assert(groups("239.0.0.69:4403",g)&&g[0].group==IP(239,0,0,69)&&g[0].port==4403&&!g[1].port);
    assert(groups("239.0.0.69:4403, 239.0.0.70:4404",g)&&g[1].port==4404);
    assert(groups("224.0.0.69:4403, 239.0.0.69:4403",g)&&g[0].group==IP(224,0,0,69)&&g[1].port==4403);
    assert(groups("",g)&&!g[0].port);
    const char *bad_group_text[]={"239.0.0.69","239.0.0.69:","239.0.0.69:0","239.0.0.69:65536","239.0.0.69:123456","10.0.0.1:4403",
        "224.0.0.251:5353","224.0.0.68:4403","239.0.0.69:4403,239.0.0.69:4403","239.0.0.69:4403,","239.0.0.69:4403 x",
        "239.0.0.1:1,239.0.0.2:2,239.0.0.3:3,239.0.0.4:4,239.0.0.5:5"};
    for(unsigned i=0;i<sizeof bad_group_text/sizeof *bad_group_text;i++)assert(!groups(bad_group_text[i],g));
    /* Formatting round trips. */
    char text[MESH_RELAY_TEXT_LEN];
    assert(peers("100.64.0.2, 192.168.1.109",p));mesh_relay_format_peers(p,text,sizeof text);assert(!strcmp(text,"100.64.0.2, 192.168.1.109"));
    uint32_t p2[MESH_RELAY_MAX_PEERS];assert(peers(text,p2)&&!memcmp(p,p2,sizeof p));
    assert(groups("239.0.0.69:4403, 239.255.255.255:65535",g));mesh_relay_format_groups(g,text,sizeof text);
    assert(!strcmp(text,"239.0.0.69:4403, 239.255.255.255:65535"));
    uint32_t full[MESH_RELAY_MAX_PEERS];for(int i=0;i<MESH_RELAY_MAX_PEERS;i++)full[i]=IP(100,100,100,100+i);
    char wide[MESH_RELAY_MAX_PEERS*17];mesh_relay_format_peers(full,wide,sizeof wide);assert(strlen(wide)<sizeof wide&&peers(wide,p2)&&!memcmp(full,p2,sizeof full));
    mesh_relay_format_peers(full,text,sizeof text);assert(strlen(text)<sizeof text);
    char tiny[8];mesh_relay_format_peers(full,tiny,sizeof tiny);assert(strlen(tiny)<sizeof tiny);

    /* Tunnel frame. */
    uint8_t payload[MESH_RELAY_MAX_PAYLOAD+1],frame[MESH_RELAY_HEADER_LEN+MESH_RELAY_MAX_PAYLOAD+1];
    for(unsigned i=0;i<sizeof payload;i++)payload[i]=(uint8_t)i;
    size_t n=mesh_relay_encap(IP(239,0,0,69),4403,payload,100,frame,sizeof frame);
    assert(n==110&&frame[0]=='M'&&frame[1]=='R'&&frame[8]==0x11&&frame[9]==0x33);
    uint32_t grp;uint16_t port;const uint8_t *pl;size_t plen;
    assert(mesh_relay_decap(frame,n,&grp,&port,&pl,&plen)&&grp==IP(239,0,0,69)&&port==4403&&plen==100&&!memcmp(pl,payload,100));
    assert(mesh_relay_encap(IP(239,0,0,69),4403,payload,MESH_RELAY_MAX_PAYLOAD,frame,sizeof frame)==MESH_RELAY_HEADER_LEN+MESH_RELAY_MAX_PAYLOAD);
    assert(!mesh_relay_encap(IP(239,0,0,69),4403,payload,MESH_RELAY_MAX_PAYLOAD+1,frame,sizeof frame));
    assert(!mesh_relay_encap(IP(239,0,0,69),4403,payload,100,frame,109));
    assert(!mesh_relay_encap(IP(239,0,0,69),4403,NULL,1,frame,sizeof frame));
    assert(mesh_relay_encap(IP(239,0,0,69),4403,NULL,0,frame,sizeof frame)==MESH_RELAY_HEADER_LEN);
    assert(mesh_relay_decap(frame,MESH_RELAY_HEADER_LEN,&grp,&port,&pl,&plen)&&plen==0);
    assert(!mesh_relay_decap(frame,MESH_RELAY_HEADER_LEN-1,&grp,&port,&pl,&plen));
    assert(!mesh_relay_decap(frame,MESH_RELAY_HEADER_LEN+MESH_RELAY_MAX_PAYLOAD+1,&grp,&port,&pl,&plen));
    n=mesh_relay_encap(IP(239,0,0,69),4403,payload,10,frame,sizeof frame);
    frame[0]='X';assert(!mesh_relay_decap(frame,n,&grp,&port,&pl,&plen));frame[0]='M';
    frame[2]=2;assert(!mesh_relay_decap(frame,n,&grp,&port,&pl,&plen));frame[2]=1;
    frame[3]=1;assert(!mesh_relay_decap(frame,n,&grp,&port,&pl,&plen));frame[3]=0;
    frame[8]=frame[9]=0;assert(!mesh_relay_decap(frame,n,&grp,&port,&pl,&plen));
    assert(!mesh_relay_decap(NULL,20,&grp,&port,&pl,&plen));

    /* Hash and duplicate window. */
    uint32_t h1=mesh_relay_hash(4403,payload,50),h2=mesh_relay_hash(4404,payload,50);
    assert(h1!=h2&&h1!=mesh_relay_hash(4403,payload,51)&&h1==mesh_relay_hash(4403,payload,50));
    mesh_relay_seen_t s;memset(&s,0,sizeof s);
    assert(!mesh_relay_seen(&s,h1,1000)&&mesh_relay_seen(&s,h1,1000+MESH_RELAY_SEEN_WINDOW_MS-1));
    assert(!mesh_relay_seen(&s,h1,1000+MESH_RELAY_SEEN_WINDOW_MS));                /* expired: relayed again */
    assert(!mesh_relay_seen(&s,0,7000)&&mesh_relay_seen(&s,0,7001));                /* hash 0 is a real value */
    memset(&s,0,sizeof s);assert(!mesh_relay_seen(&s,h2,0xfffffff0u)&&mesh_relay_seen(&s,h2,0x10u));   /* timer wrap */
    memset(&s,0,sizeof s);
    for(uint32_t i=0;i<MESH_RELAY_SEEN_SLOTS;i++)assert(!mesh_relay_seen(&s,100+i,5000));
    assert(mesh_relay_seen(&s,100,5001));
    assert(!mesh_relay_seen(&s,999,5002));                                           /* overwrites the oldest slot */
    assert(!mesh_relay_seen(&s,100,5003));

    /* Lookups. */
    c=on();c.peers[2]=IP(100,64,0,9);c.groups[2].group=IP(239,0,0,70);c.groups[2].port=4404;
    assert(mesh_relay_is_peer(&c,IP(100,64,0,9))&&!mesh_relay_is_peer(&c,IP(100,64,0,3))&&!mesh_relay_is_peer(&c,0));
    assert(mesh_relay_port_owner(&c,4403)==0&&mesh_relay_port_owner(&c,4404)==2);
    assert(mesh_relay_port_owner(&c,4405)<0&&mesh_relay_port_owner(&c,0)<0);

    /* TCP 4403 from the tunnel. */
    mesh_relay_tcp_acl_t a;
    mesh_relay_default_config(&c);mesh_relay_tcp_acl_from_config(&c,&a);
    assert(mesh_relay_tcp_acl_open(&a)&&mesh_relay_tcp_acl_allows(&a,IP(100,64,0,50),true));          /* defaults: as before */
    c.peers[0]=IP(100,64,0,2);c.peer_tcp[0]=1;c.peers[2]=IP(100,64,0,3);c.peer_tcp[2]=0;
    mesh_relay_tcp_acl_from_config(&c,&a);
    assert(!mesh_relay_tcp_acl_open(&a));
    assert(mesh_relay_tcp_acl_allows(&a,IP(100,64,0,2),true)&&!mesh_relay_tcp_acl_allows(&a,IP(100,64,0,3),true));
    assert(mesh_relay_tcp_acl_allows(&a,IP(100,64,0,50),true)&&mesh_relay_tcp_acl_allows(&a,IP(192,168,7,5),false));
    c.tailnet_tcp=0;mesh_relay_tcp_acl_from_config(&c,&a);
    assert(!mesh_relay_tcp_acl_allows(&a,IP(100,64,0,50),true)&&!mesh_relay_tcp_acl_allows(&a,0,false));
    assert(mesh_relay_tcp_acl_allows(&a,IP(100,64,0,2),true));
    /* Subnets the peers advertise: the longest prefix decides; /0 and other devices' own addresses do not count. */
    a.route_count[0]=2;a.routes[0][0]=(mesh_relay_route_t){0xc0a80000u,16};a.routes[0][1]=(mesh_relay_route_t){0,0};
    a.route_count[2]=1;a.routes[2][0]=(mesh_relay_route_t){0xc0a80700u,24};
    assert(mesh_relay_tcp_acl_allows(&a,IP(192,168,1,20),false));       /* 192.168.0.0/16 of the trusted peer */
    assert(!mesh_relay_tcp_acl_allows(&a,IP(192,168,7,20),false));      /* 192.168.7.0/24 of the other one wins */
    assert(!mesh_relay_tcp_acl_allows(&a,IP(192,168,1,20),true));       /* that address is a Tailnet device itself */
    assert(!mesh_relay_tcp_acl_allows(&a,IP(10,1,2,3),false));          /* nobody's subnet, not the /0 */
    a.routes[0][0]=(mesh_relay_route_t){0xc0a80114u,32};
    assert(mesh_relay_tcp_acl_allows(&a,IP(192,168,1,20),false)&&!mesh_relay_tcp_acl_allows(&a,IP(192,168,1,21),false));
    a.route_count[0]=MESH_RELAY_PEER_ROUTES+5;                           /* a damaged count stays inside the table */
    (void)mesh_relay_tcp_acl_allows(&a,IP(192,168,1,21),false);
    c.peer_tcp[2]=1;c.tailnet_tcp=1;mesh_relay_tcp_acl_from_config(&c,&a);assert(mesh_relay_tcp_acl_open(&a));
    /* The tenth peer counts like the first. */
    mesh_relay_default_config(&c);c.tailnet_tcp=0;c.peers[9]=IP(100,64,0,19);c.peer_tcp[9]=1;mesh_relay_tcp_acl_from_config(&c,&a);
    a.route_count[9]=1;a.routes[9][0]=(mesh_relay_route_t){0x0a090000u,16};
    assert(mesh_relay_tcp_acl_allows(&a,IP(100,64,0,19),true)&&mesh_relay_tcp_acl_allows(&a,IP(10,9,1,1),false)&&!mesh_relay_tcp_acl_allows(&a,IP(10,8,1,1),false));
    puts("mesh relay core: ok");
    return 0;
}
'''


def main():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        flags = ['-std=c11', '-Wall', '-Wextra', '-Werror', '-Wno-unused-function', '-I', str(ROOT / 'main')]
        if os.environ.get('MESH_RELAY_SANITIZE') == '1':
            flags += ['-fsanitize=address,undefined', '-fno-omit-frame-pointer']
        c = path / 'mesh_relay.c'
        c.write_text(PROGRAM, encoding='utf-8')
        binary = path / ('mesh_relay.exe' if os.name == 'nt' else 'mesh_relay')
        subprocess.run([os.environ.get('CC', 'gcc'), *flags, str(c), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True, timeout=60)


if __name__ == '__main__':
    main()
