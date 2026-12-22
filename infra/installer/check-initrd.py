#!/usr/bin/env python3
"""Check an initrd the way the kernel unpacks it (init/initramfs.c).

Every gzip member of the file is a cpio archive, they are unpacked into
one rootfs in order: an entry whose type differs from the existing object
replaces it (clean_path), regular files are rewritten (O_TRUNC), a symlink
is never replaced once it exists. Then the chain that the kernel needs to
run /init is resolved through the symlinks of the resulting tree.

usage: check-initrd.py initrd.gz [kernel-release]
"""
import stat
import sys
import zlib

S_IFMT = 0o170000


class Tree:
	def __init__(self):
		self.obj = {}  # path -> (type, target or None)

	@staticmethod
	def parent(path):
		return path.rsplit("/", 1)[0] or "/"

	def resolve(self, path, follow_last=True):
		"""Resolve the symlinks of the path; the last component is not
		followed unless follow_last (lstat semantics). Returns the path
		or None on a dangling link."""
		parts = path.strip("/").split("/") if path != "/" else []
		res = []
		hops = 0
		for i, part in enumerate(parts):
			if part in ("", "."):
				continue
			if part == "..":
				if res:
					res.pop()
				continue
			res.append(part)
			cur = "/" + "/".join(res)
			obj = self.obj.get(cur)
			if obj and obj[0] == stat.S_IFLNK and (follow_last or i < len(parts) - 1):
				hops += 1
				if hops > 40:
					return None
				target = obj[1]
				base = [] if target.startswith("/") else list(res[:-1])
				rest = target.strip("/").split("/") + parts[i + 1:]
				return self.resolve("/" + "/".join(base + rest), follow_last)
		return "/" + "/".join(res)

	def lstat(self, path):
		return self.obj.get(self.resolve(path, follow_last=False))

	def clean_path(self, path, mode):
		st = self.lstat(path)
		if st and (st[0] ^ mode) & S_IFMT:
			del self.obj[self.resolve(path, follow_last=False)]

	def mkdir(self, path, mode):
		real = self.resolve(path)
		if real not in self.obj:
			self.obj[real] = (stat.S_IFDIR, None)

	def symlink(self, target, path):
		real = self.resolve(path, follow_last=False)
		if real not in self.obj:
			self.obj[real] = (stat.S_IFLNK, target)

	def create(self, path, mode):
		self.clean_path(path, mode)
		real = self.resolve(path)
		if real is not None:
			self.obj[real] = (mode & S_IFMT, None)


def cpio_entries(data):
	pos = 0
	while pos + 110 <= len(data):
		if data[pos:pos + 6] not in (b"070701", b"070702"):
			raise ValueError("not a cpio header at %d: %r" % (pos, data[pos:pos + 16]))
		f = lambda o, n: int(data[pos + o:pos + o + n], 16)
		mode, nlink, size, namesize = f(14, 8), f(38, 8), f(54, 8), f(94, 8)
		name = data[pos + 110:pos + 110 + namesize - 1].decode()
		pos = (pos + 110 + namesize + 3) & ~3
		body = data[pos:pos + size]
		pos = (pos + size + 3) & ~3
		if name == "TRAILER!!!":
			return
		yield name, mode, nlink, body


def gzip_members(data):
	pos, n = 0, len(data)
	while pos < n:
		if data[pos] == 0:
			pos += 1
			continue
		d = zlib.decompressobj(31)
		out = d.decompress(data[pos:])
		if not d.eof:
			raise ValueError("truncated gzip member at %d" % pos)
		pos = n - len(d.unused_data)
		yield out


def main():
	if len(sys.argv) < 2:
		sys.exit(__doc__)
	kver = sys.argv[2] if len(sys.argv) > 2 else None
	data = open(sys.argv[1], "rb").read()
	tree = Tree()
	links = {}
	members = 0
	for out in gzip_members(data):
		members += 1
		for name, mode, nlink, body in cpio_entries(out):
			kind = mode & S_IFMT
			if kind == stat.S_IFDIR:
				tree.clean_path(name, mode)
				tree.mkdir(name, mode)
			elif kind == stat.S_IFLNK:
				tree.clean_path(name, mode)
				tree.symlink(body.decode(), name)
			elif kind == stat.S_IFREG:
				if nlink > 1:
					key = (mode, nlink, len(body))
					links.setdefault(key, name)
				tree.create(name, mode)
			else:
				tree.create(name, mode)
	print("archives: %d, objects: %d" % (members, len(tree.obj)))

	def show(path):
		st = tree.lstat(path)
		if st is None:
			print("  MISSING  %s" % path)
			return None
		kind = {stat.S_IFDIR: "dir", stat.S_IFREG: "file", stat.S_IFLNK: "symlink"}.get(st[0], "node %o" % st[0])
		real = tree.resolve(path)
		print("  %-8s %s%s" % (kind, path, (" -> " + st[1] + (" => " + real if real else " (dangling)")) if st[0] == stat.S_IFLNK else (" => " + (real or "(dangling)"))))
		return st

	ok = True
	print("top level:")
	for p in ("/lib", "/bin", "/sbin"):
		show(p)
	print("the chain of /init:")
	for p in ("/init", "/bin/sh", "/bin/busybox", "/lib/ld-linux-aarch64.so.1", "/lib/aarch64-linux-gnu/libc.so.6"):
		st = show(p)
		if st is None or (st[0] not in (stat.S_IFREG, stat.S_IFLNK) and p != "/lib/ld-linux-aarch64.so.1"):
			ok = False
		elif st[0] == stat.S_IFLNK and tree.resolve(p) is None:
			ok = False
	if kver:
		print("modules of the kernel:")
		for p in ("modules.dep", "modules.alias", "modules.builtin"):
			p = "/lib/modules/%s/%s" % (kver, p)
			if show(p) is None:
				ok = False
	print("RESULT:", "ok" if ok else "BROKEN")
	sys.exit(0 if ok else 1)


if __name__ == "__main__":
	main()
