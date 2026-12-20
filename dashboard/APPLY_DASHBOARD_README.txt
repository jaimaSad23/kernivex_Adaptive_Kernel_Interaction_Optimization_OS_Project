KERNIVEX dashboard patch (rich UI, proposal section 6.10)

1. Extract this ZIP into the project root (D:\kernivex_Adaptive_Kernel_Interaction_Optimization_OS_Project), choose "Replace files".
2. Delete the two old files that the new page no longer uses (in Command Prompt, from the project root):
     del dashboard\static\app.js
     del dashboard\static\run.js
3. In a Command Prompt with the venv active, from the project root:
     powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\verify_m20.ps1
   Expected: the dashboard tests print "Ran 22 tests ... OK", then the server starts.
4. Open http://127.0.0.1:5000 and press Ctrl+F5.
5. Optional full check: ctest --test-dir build --output-on-failure  -> still 244 of 244 (no new CTest registrations).
