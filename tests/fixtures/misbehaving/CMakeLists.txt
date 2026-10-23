# Test plugins that crash or hang when scanned (TestPlugins.cpp, LABEL_TEST_MISBEHAVE). In their own
# folder so the other tests' scans of tests/fixtures never meet them.
label_add_test_plugin(LabelTestCrash "Label Test Crash" Ltc1 FALSE 1)
label_add_test_plugin(LabelTestHang "Label Test Hang" Lth1 FALSE 2)
