#!/usr/bin/env python3
"""Sends one command to a running game's --harness_socket and prints the reply: tsap1_sock.py <socket> <command...>"""
import socket, sys

s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
s.connect(sys.argv[1])
s.sendall((" ".join(sys.argv[2:]) + "\n").encode())
print(s.recv(65536).decode().strip())
