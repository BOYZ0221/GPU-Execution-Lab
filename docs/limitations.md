# Limitations

- Results describe one Windows Intel Arc A770 environment. Two DXGI logical identities were observed; only the first mapped to a PnP PCI address. The physical board count remains UNKNOWN. AMD and NVIDIA are future validation platforms.
- Present calls and ETW Start/Stop pairs are different units from displayed frames. No same-capture PresentMon CSV or actual displayed-frame observation is available for the reported experiment.
- Eager/lazy results depend on where preparation is measured. Driver and filesystem caches were not controlled. Reopening the application library occurred within the same process and device.
- The Memory experiment includes full verification readback. Its rankings can change with size, update pattern, driver, queue or consumer. The three paths are measurements in the recorded setup.
- P95 uses nearest rank. At six or eight process observations the P95 is the maximum and remains descriptive.
