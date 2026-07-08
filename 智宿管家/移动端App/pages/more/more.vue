<template>
	<view class="page">
		<view class="topbar">
			<button class="back-btn" @click="goBack">返回</button>
			<view class="page-title">设备控制</view>
		</view>

		<view class="panel">
			<view class="button-grid">
				<button class="control-btn nfc-btn" @click="goToNfcConfig">
					<view class="btn-title">NFC 配置</view>
					<view class="btn-desc">配置、删除、查看 NFC 卡</view>
				</button>
				<button class="control-btn open-btn" @click="openDoor">
					<view class="btn-title">远程开门</view>
					<view class="btn-desc">向 NFC 属性发送 DDDD</view>
				</button>
				<button class="control-btn finger-btn" @click="fingerConfig">
					<view class="btn-title">指纹配置</view>
					<view class="btn-desc">录入、查看、统计指纹</view>
				</button>
				<button class="control-btn storage-btn" @click="goToStorageConfig">
					<view class="btn-title">存储情况</view>
					<view class="btn-desc">开启、关闭、查看存储</view>
				</button>
			</view>

			<view class="status-section">
				<view class="status-title">操作状态</view>
				<view class="status-message">{{ statusMessage }}</view>
			</view>
		</view>
	</view>
</template>

<script>
const { createCommonToken } = require('@/key.js')

export default {
	data() {
		return {
			token: null,
			statusMessage: '等待操作...'
		}
	},
	onLoad() {
		this.initToken()
	},
	methods: {
		initToken() {
			try {
				const params = {
					author_key: 'MWQ4ZmQ2NWJlOGQ0NDA3YTg4YzJmNmQ3ZTA5ZTM1MGM=',
					version: '2022-05-01',
					user_id: '421372'
				}
				this.token = createCommonToken(params)
			} catch (error) {
				console.error('Token 初始化失败:', error)
				this.statusMessage = '认证初始化失败'
			}
		},
		goBack() {
			uni.navigateBack()
		},
		goToNfcConfig() {
			uni.navigateTo({
				url: '/pages/nfc-config/nfc-config'
			})
		},
		goToStorageConfig() {
			uni.navigateTo({
				url: '/pages/storage-config/storage-config'
			})
		},
		openDoor() {
			this.sendDoorCommand('DDDD')
		},
		sendDoorCommand(command) {
			this.statusMessage = `正在发送开门指令 ${command}...`
			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/set-device-desired-property',
				method: 'POST',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: 'test_1',
					params: {
						NFC: command
					}
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					console.log('开门指令发送成功:', res)
					this.statusMessage = `开门指令 ${command} 已发送`
					uni.showToast({
						title: '开门指令已发送',
						icon: 'success'
					})
				},
				fail: (err) => {
					console.error('开门指令发送失败:', err)
					this.statusMessage = `开门指令 ${command} 发送失败`
					uni.showToast({
						title: '开门指令发送失败',
						icon: 'none'
					})
				}
			})
		},
		fingerConfig() {
			uni.navigateTo({
				url: '/pages/finger-config/finger-config'
			})
		}
	}
}
</script>

<style>
.page {
	min-height: 100vh;
	background: #eef5f8;
	padding: 28rpx;
	box-sizing: border-box;
}

.topbar {
	display: flex;
	align-items: center;
	gap: 24rpx;
	margin-bottom: 26rpx;
}

.back-btn {
	width: 140rpx;
	height: 68rpx;
	line-height: 68rpx;
	border-radius: 12rpx;
	background: #fff;
	color: #17202a;
	font-size: 28rpx;
}

.page-title {
	font-size: 40rpx;
	font-weight: 700;
	color: #17202a;
}

.panel {
	background: #fff;
	border: 2rpx solid #d9e5ea;
	border-radius: 16rpx;
	padding: 28rpx;
}

.button-grid {
	display: flex;
	flex-direction: column;
	gap: 20rpx;
}

.control-btn {
	height: 142rpx;
	border-radius: 14rpx;
	color: #fff;
	text-align: left;
	padding: 26rpx 30rpx;
	box-sizing: border-box;
}

.btn-title {
	font-size: 32rpx;
	font-weight: 700;
}

.btn-desc {
	margin-top: 10rpx;
	font-size: 24rpx;
	opacity: 0.88;
}

.nfc-btn {
	background: #1f7a8c;
}

.open-btn {
	background: #2f9e44;
}

.finger-btn {
	background: #5f3dc4;
}

.storage-btn {
	background: #f08c00;
}

.status-section {
	margin-top: 28rpx;
	padding: 24rpx;
	background: #f6fafb;
	border-radius: 14rpx;
}

.status-title {
	font-size: 28rpx;
	font-weight: 700;
	color: #17202a;
	margin-bottom: 14rpx;
}

.status-message {
	font-size: 26rpx;
	color: #3d4b55;
	word-break: break-all;
}
</style>
