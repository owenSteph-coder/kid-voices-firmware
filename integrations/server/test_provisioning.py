import pytest
from provision_voice_device import endpoint

@pytest.mark.parametrize("url",["https://192.168.1.2:8443","https://192.168.1.20:8443","https://10.0.0.1:443"])
def test_private_https_endpoint(url): assert endpoint(url)==url

@pytest.mark.parametrize("url",["http://192.168.1.2:8443","https://127.0.0.1:8443","https://example.com:8443","https://8.8.8.8:8443","https://192.168.1.2:8443/audio","https://user:secret@192.168.1.2:8443","https://192.168.1.2:8443?token=bad"])
def test_invalid_provision_endpoint(url):
    with pytest.raises(ValueError): endpoint(url)
