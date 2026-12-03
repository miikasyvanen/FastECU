ROOT_DRIVER = "modules/ecu/flash_ecu_subaru_hitachi_sh72543r_can"

def decode_source(raw):
    return raw.decode("utf-8-sig", errors="surrogateescape").replace("\r\n", "\n")
