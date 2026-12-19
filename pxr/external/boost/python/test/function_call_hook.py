#
# Copyright 2026 Pixar
# Licensed under the terms set forth in the LICENSE.txt file available at
# https://openusd.org/license.
#
'''
>>> from function_call_hook_ext import *

Without a hook installed, nothing is recorded.

>>> add(1, 2)
3
>>> calls()
[]

>>> install()

Module functions, methods, constructors, and property accessors all go
through the hook, and the hook sees their names.

>>> add(1, 2)
3
>>> x = X()
>>> x.get()
0
>>> x.value = 5
>>> x.value
5
>>> X.count = 3
>>> X.count
3
>>> calls()
['function_call_hook_ext.add', 'function_call_hook_ext.X.__init__', 'function_call_hook_ext.X.get', 'function_call_hook_ext.X.value', 'function_call_hook_ext.X.value', 'function_call_hook_ext.X.count', 'function_call_hook_ext.X.count']

So do functions on lazily created classes, such as iterators.

>>> list(x)
[1, 2]
>>> [c.split('.')[-2:] for c in calls()]
[['X', '__iter__'], ['iterator', '__next__'], ['iterator', '__next__'], ['iterator', '__next__']]

Functions marked to bypass the hook do not go through it.

>>> bypassed()
1
>>> calls()
[]

If the hook fails the call, the failure is raised.

>>> set_fail_after_call(True)
>>> add(1, 2)
Traceback (most recent call last):
...
RuntimeError: failed by hook
>>> set_fail_after_call(False)
>>> calls()
['function_call_hook_ext.add']

After uninstalling, nothing is recorded.

>>> uninstall()
>>> add(1, 2)
3
>>> calls()
[]
'''

def run(args = None):
    import sys
    import doctest

    if args is not None:
        sys.argv = args
    return doctest.testmod(sys.modules.get(__name__))

if __name__ == '__main__':
    print("running...")
    import sys
    status = run()[0]
    if (status == 0): print("Done.")
    sys.exit(status)
