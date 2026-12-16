#!/usr/bin/env python3
# ue4auto.py - double-click / run with NO arguments:  python ue4auto.py   (see ue4_all.py and ue4cfg.py for what it does)
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ue4_all
if __name__ == "__main__":
    sys.exit(ue4_all.main())
