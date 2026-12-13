#!/usr/bin/env python3
"""Stage the original Frank header ABI, not the FDOS C runtime headers."""
import argparse
import hashlib
from pathlib import Path
from urllib.request import urlopen

REV = "ab53dbd596049701e0a99f84ee65feaacbfca550"
BASE = f"https://raw.githubusercontent.com/rh1tech/frank-dev/{REV}/"
# Git blob IDs from the pinned tree, checked over canonical LF bytes.
HEADERS = {
    "alloca.h": "77da536e2ff5eb2a1644da7b6b88022a21e63d91",
    "assert.h": "2037683e9b0795aa2853920c3ed6f396be86d595",
    "cJSON.h": "cab5feb427725f8e5c82287f7fe59481b609b9b5",
    "ctype.h": "072d3f2a19339b915d9a2ea17ba171ef1edf69b5",
    "dirent.h": "3b116f664b45edb6115c2792d512b885f87fd62b",
    "errno.h": "424a7f97a24d5f93ae54b492ab294c7d12870546",
    "fcntl.h": "47c0eb6fb504f98d56cdde2b961a2254c4322154",
    "fenv.h": "1313cfe145ec7e1382e955cec7c28a8378339b2e",
    "fk.h": "0894d8cb9efc4d885e795f0e4eb610a1ec2542db",
    "float.h": "5252bc4de067fbd35ca6868e961d37f6251217e7",
    "inttypes.h": "857c1774e87f350f2037621babf15c0b947929cc",
    "limits.h": "b1d28b65dd23f596badef5549e762c5fc196eb32",
    "math.h": "d7559bdad95b61c847c62a5d92500ff4d9a012db",
    "re.h": "69facc683f07b51309b1ece3bd6a7b2d172fee5a",
    "setjmp.h": "3eff12a5c99e74c150f8173d0c98a175ecc4367f",
    "stdalign.h": "f47cc4642dd382fa2a5e6ef4838859d57b2e3b7b",
    "stdarg.h": "0770183a78d78ba4307e1e6d86a1ee57dff3455a",
    "stdbool.h": "72302e6009aff85afa0e55d176d19ba816700613",
    "stddef.h": "610a45ed54faf8499c7d52d3b6e0776dd6b97e8a",
    "stdint.h": "3e98e8e1bbfe2c540afbff9df4a1a1cb2795e6d7",
    "stdio.h": "458af4b115a01be1b337bf763321a40420540788",
    "stdlib.h": "8a2a9989519c86d9aa09caf4a1d496fd85dbffa7",
    "string.h": "1e0056a54f468a04ed2059e5cb941a751fbefab0",
    "strings.h": "611a61d275fb8441c2aeba41b018c8130dfc4cfd",
    "sys/stat.h": "23aee078d9c9e981fe1ea130b2b56f4bfd3474d9",
    "sys/time.h": "336fe57102a70fece7fd0078426fd941a39ed0f2",
    "sys/types.h": "c51cd89fbaab0678ac36b9db184147eccdb1d869",
    "time.h": "f6829bbdef1b401737a6e758d33d6348ba29684e",
    "unistd.h": "910ec00ab5e35207a9595d583fd6856696113bc6",
}


def blob_id(data):
    return hashlib.sha1(f"blob {len(data)}\0".encode() + data).hexdigest()


def stage(relative, dest, expected, local=None):
    if dest.is_file() and blob_id(dest.read_bytes()) == expected:
        return
    if local:
        data = (local / relative).read_bytes().replace(b"\r\n", b"\n")
    else:
        with urlopen(BASE + relative, timeout=30) as response:
            data = response.read()
    if blob_id(data) != expected:
        raise ValueError(f"Unexpected content: {relative}")
    dest.parent.mkdir(parents=True, exist_ok=True)
    dest.write_bytes(data)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--local", default="")
    args = parser.parse_args()
    local = Path(args.local) if args.local else None
    for name, expected in HEADERS.items():
        stage("src/cc/include/" + name, args.output / "INCLUDE" / name, expected, local)
    stage("LICENSE", args.output / "FRANK-LICENSE.txt", "f288702d2fa16d3cdf0035b15a9fcbc552cd88e7", local)
    print(f"Staged {len(HEADERS)} Frank headers in {args.output / 'INCLUDE'}")


if __name__ == "__main__":
    main()
