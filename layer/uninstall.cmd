@echo off
reg delete "HKCU\SOFTWARE\Khronos\Vulkan\ImplicitLayers" /v "%~dp0wcap_layer.json" /f
pause
