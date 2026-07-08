<template>
	<view class="page">
		<view class="topbar">
			<button class="back-btn" @click="goBack">返回</button>
			<view class="page-title">存储情况</view>
		</view>

		<view class="panel">
			<view class="data-section">
				<view class="section-title">Data 显示</view>
				<view class="data-display">{{ dataValue || '等待读取 Data 数据...' }}</view>
				<view class="tips">最后更新：{{ updateTime }}</view>
			</view>

			<view class="config-buttons">
				<button class="control-btn start-btn" @click="sendStartCommand">开启存储</button>
				<button class="control-btn stop-btn" @click="sendStopCommand">关闭存储</button>
				<button class="control-btn view-btn" @click="sendViewCommand">查看存储</button>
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
			dataValue: '',
			statusMessage: '等待操作...',
			updateTime: '--',
			token: null,
			timer: null
		}
	},
	onLoad() {
		this.initToken()
	},
	onShow() {
		this.startDataRefresh()
	},
	onHide() {
		this.stopDataRefresh()
	},
	onUnload() {
		this.stopDataRefresh()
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
		startDataRefresh() {
			this.stopDataRefresh()
			this.timer = setInterval(() => {
				this.fetchStorageData()
			}, 2000)
		},
		stopDataRefresh() {
			if (this.timer) {
				clearInterval(this.timer)
				this.timer = null
			}
		},
		goBack() {
			uni.navigateBack()
		},
		sendStartCommand() {
			this.sendStorageCommand('开启存储')
		},
		sendStopCommand() {
			this.sendStorageCommand('关闭存储')
		},
		sendViewCommand() {
			this.sendStorageCommand('查看存储')
		},
		sendStorageCommand(command) {
			this.statusMessage = `正在发送 ${command} 指令...`
			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/set-device-desired-property',
				method: 'POST',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: 'test_1',
					params: {
						Data: command
					}
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					console.log('存储指令发送成功:', res)
					this.statusMessage = `${command} 指令已发送`
					uni.showToast({
						title: '指令已发送',
						icon: 'success'
					})
					setTimeout(() => {
						this.fetchStorageData()
					}, 1000)
				},
				fail: (err) => {
					console.error('存储指令发送失败:', err)
					this.statusMessage = `${command} 指令发送失败`
					uni.showToast({
						title: '指令发送失败',
						icon: 'none'
					})
				}
			})
		},
		fetchStorageData() {
			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/query-device-property',
				method: 'GET',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: 'test_1'
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					if (res.data && res.data.data) {
						let foundDataValue = false
						res.data.data.forEach(item => {
							if (item.identifier === 'Data') {
								this.dataValue = item.value || '无数据'
								foundDataValue = true
							}
						})
						this.updateTime = this.getCurrentTime()
						if (!foundDataValue) this.fetchDesiredData()
					}
				},
				fail: (err) => {
					console.error('存储数据读取失败:', err)
				}
			})
		},
		fetchDesiredData() {
			uni.request({
				url: 'https://iot-api.heclouds.com/thingmodel/query-device-desired-property',
				method: 'GET',
				data: {
					product_id: 'CC3Z1xRJv3',
					device_name: 'test_1'
				},
				header: {
					authorization: this.token
				},
				success: (res) => {
					const desired = res.data && res.data.data
					let desiredValue = null

					if (Array.isArray(desired)) {
						desired.forEach(item => {
							if (item.identifier === 'Data') desiredValue = item.value
						})
					} else if (desired && desired.Data !== undefined) {
						desiredValue = desired.Data && desired.Data.value !== undefined ? desired.Data.value : desired.Data
					}

					if (desiredValue !== null && desiredValue !== undefined) {
						this.dataValue = desiredValue === '' ? '无数据' : desiredValue.toString()
						this.updateTime = this.getCurrentTime()
					}
				},
				fail: (err) => {
					console.error('期望值读取失败:', err)
				}
			})
		},
		getCurrentTime() {
			const now = new Date()
			const hours = now.getHours().toString().padStart(2, '0')
			const minutes = now.getMinutes().toString().padStart(2, '0')
			const seconds = now.getSeconds().toString().padStart(2, '0')
			return `${hours}:${minutes}:${seconds}`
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

.data-section,
.status-section {
	padding: 24rpx;
	background: #f6fafb;
	border-radius: 14rpx;
}

.section-title,
.status-title {
	font-size: 28rpx;
	font-weight: 700;
	color: #17202a;
	margin-bottom: 18rpx;
}

.data-display {
	min-height: 88rpx;
	padding: 20rpx;
	background: #fff;
	border-radius: 12rpx;
	font-size: 28rpx;
	color: #17202a;
	word-break: break-all;
}

.tips {
	margin-top: 16rpx;
	font-size: 24rpx;
	color: #84919a;
}

.config-buttons {
	display: flex;
	flex-direction: column;
	gap: 18rpx;
	margin: 28rpx 0;
}

.control-btn {
	height: 86rpx;
	line-height: 86rpx;
	border-radius: 12rpx;
	color: #fff;
	font-size: 30rpx;
}

.start-btn {
	background: #2f9e44;
}

.stop-btn {
	background: #c92a2a;
}

.view-btn {
	background: #1f7a8c;
}

.status-message {
	font-size: 26rpx;
	color: #3d4b55;
	word-break: break-all;
}
</style>
