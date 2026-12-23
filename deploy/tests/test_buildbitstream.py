"""Tests for the cleanup of build farm hosts by `firesim buildbitstream`."""

import logging
import signal
import sys
from importlib.machinery import SourceFileLoader
from importlib.util import module_from_spec, spec_from_loader
from pathlib import Path
from unittest.mock import MagicMock

import pytest

DEPLOY_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(DEPLOY_DIR))

from buildtools import buildfarm
from buildtools.buildconfigfile import BuildConfigFile


def load_manager():
    """Import the `firesim` script, which has no `.py` extension."""
    loader = SourceFileLoader("firesim_manager", str(DEPLOY_DIR / "firesim"))
    module = module_from_spec(spec_from_loader(loader.name, loader))
    loader.exec_module(module)
    # normally set up by the script's `__main__` block
    module.rootLogger = logging.getLogger()
    return module


manager = load_manager()


def run_buildbitstream(config):
    manager.TASKS["buildbitstream"]["task"](config)


class FakeBitBuilder:
    def replace_rtl(self):
        pass

    def build_driver(self):
        pass

    def build_bitstream(self, bypass=False):
        raise Exception("build step failed")


@pytest.fixture(autouse=True)
def restore_sigint_handler():
    handler = signal.getsignal(signal.SIGINT)
    yield
    signal.signal(signal.SIGINT, handler)


@pytest.fixture
def terminate(mocker):
    """Stub out AWS and return the mock which terminates instances."""
    instances = [
        MagicMock(id=f"i-{n}", private_ip_address=f"10.0.0.{n}") for n in (1, 2)
    ]
    mocker.patch.object(
        buildfarm, "launch_instances", side_effect=[[i] for i in instances]
    )
    mocker.patch.object(buildfarm, "wait_on_instance_launches")
    return mocker.patch.object(buildfarm, "terminate_instances")


def make_build_config_file():
    """A config with two builds on an AWS EC2 build farm."""
    build_farm = object.__new__(buildfarm.AWSEC2)
    build_farm.build_hosts = []
    for arg in (
        "build_farm_tag",
        "instance_type",
        "build_instance_market",
        "spot_interruption_behavior",
        "spot_max_price",
        "dest_build_dir",
    ):
        setattr(build_farm, arg, "unused")

    config = object.__new__(BuildConfigFile)
    config.forceterminate = False
    config.build_farm = build_farm
    config.build_ip_set = set()
    config.builds_list = []
    for n in (1, 2):
        build = MagicMock(bitbuilder=FakeBitBuilder())
        build.name = f"build{n}"
        config.builds_list.append(build)
    return config


def terminated(terminate):
    return [c.args[0] for c in terminate.call_args_list]


def test_hosts_released_when_a_build_raises(terminate):
    with pytest.raises(SystemExit) as e:
        run_buildbitstream(make_build_config_file())

    assert e.value.code == 1
    assert terminated(terminate) == [["i-1"], ["i-2"]]


def test_hosts_released_when_a_launch_fails(terminate):
    buildfarm.launch_instances.side_effect = [
        [MagicMock(id="i-1")],
        Exception("no capacity"),
    ]

    with pytest.raises(Exception, match="no capacity"):
        run_buildbitstream(make_build_config_file())

    assert terminated(terminate) == [["i-1"]]


def test_failed_release_does_not_skip_other_hosts(terminate):
    terminate.side_effect = [Exception("API error"), None]

    with pytest.raises(Exception, match="Unable to release build hosts for: build1"):
        run_buildbitstream(make_build_config_file())

    assert terminated(terminate) == [["i-1"], ["i-2"]]


def test_hosts_kept_when_user_declines_on_ctrl_c(terminate, mocker):
    mocker.patch.object(manager, "firesim_input", return_value="no")
    buildfarm.wait_on_instance_launches.side_effect = lambda _: signal.raise_signal(
        signal.SIGINT
    )

    with pytest.raises(SystemExit) as e:
        run_buildbitstream(make_build_config_file())

    assert e.value.code == 0
    assert terminated(terminate) == []
